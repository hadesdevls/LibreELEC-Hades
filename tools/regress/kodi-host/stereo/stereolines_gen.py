#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""stereolines_gen.py <kodi tree> <folder>: what xbmc/windowing/gbm/StereoLines.cpp needs of Kodi, small and in the hands
of stereolines_test.cpp, with the texts of the tree in each language; and that CWinSystemGbm::GetStereoOutputMode() tells
it, only where a half layout goes out with fewer lines"""
import pathlib
import re
import sys

tree, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
source = (tree / 'xbmc/windowing/gbm/StereoLines.cpp').read_text(encoding='utf-8')
gbm = (tree / 'xbmc/windowing/gbm/WinSystemGbm.cpp').read_text(encoding='utf-8')
branch = re.search(r'if \(choice\.layout != STEREO::Layout::FRAME_PACKING && timing\.iScreenHeight < entry\.iScreenHeight\)\n'
                   r'    \{\n(.*?)\n    \}\n', gbm, re.S)
if gbm.count('STEREO_LINES::GoesOut(') != 1 or not branch or not re.search(
        r'STEREO_LINES::GoesOut\(\{sideBySide, timing\.iScreenWidth, timing\.iScreenHeight, entry\.iScreenWidth,\s*'
        r'entry\.iScreenHeight\},\s*m_edidHash\);', branch.group(1)):
    sys.exit('the window system does not tell it, or not only there')
# (these are Kodi's own, with nothing of the rest behind them)
own = {'StereoLines.h', 'drm/DRMStereo.h', 'guilib/StereoOutputChoice.h'}
for name in re.findall(r'#include "([^"]+)"', source):
    if name not in own:
        (out / name).parent.mkdir(parents=True, exist_ok=True)
        (out / name).write_text('#include "stereolines_stub.h"\n', encoding='utf-8')
names = {n: i for n, i in re.findall(r'(SETTING_\w+)\s*=\s*"([^"]+)"', (tree / 'xbmc/settings/Settings.h').read_text(encoding='utf-8'))
         if n in source}
texts = []
for lang, path in [('en_gb', 'addons/resource.language.en_gb/resources/strings.po')] + [
        (l, f'system/language-overlay/resource.language.{l}/strings.po') for l in ('es_es', 'es_ar', 'es_mx')]:
    po = (tree / path).read_text(encoding='utf-8')
    for n in sorted({int(x) for x in re.findall(r'(?<!\d)(59979|6699\d)(?!\d)', source)}):
        m = re.search(r'msgctxt "#%d"\nmsgid "(.*)"\nmsgstr "(.*)"\n' % n, po)
        if m and m.group(1 if lang == 'en_gb' else 2):
            texts.append('{{"%s", %d}, "%s"}' % (lang, n, m.group(1 if lang == 'en_gb' else 2)))
settings = (tree / 'system/settings/settings.xml').read_text(encoding='utf-8')
for name in names.values():
    if '<setting id="%s"' % name not in settings:
        sys.exit('no setting %s' % name)
(out / 'stereolines_stub.h').write_text('''// what StereoLines.cpp takes of Kodi (stereolines_gen.py)
#pragma once
#include "guilib/StereoOutputChoice.h"
#include "network/ProjectorStereo.h"
#include <atomic>
#include <cstdint>
#include <format>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
struct World
{
  std::mutex lock;
  std::string language = "en_gb";
  std::map<std::string, std::string> settings;
  std::vector<std::thread> jobs;
  std::vector<std::string> log;
  std::atomic<bool> playing{true}, stopping{false}, open{false}, closed{false};
  std::atomic<RenderStereoMode> mode{RenderStereoMode::SPLIT_VERTICAL};
  std::atomic<PROJECTOR::CanStereo> can{PROJECTOR::CanStereo::NO};
  int saves = 0;
  int set = 0; //!< the resolution
  int asked = 0;
  int answer = 0; //!< 1 yes, -1 no, 0 nothing
  std::string heading, text, no, yes;
  uint32_t closes = 0;
};
World& W();
inline const std::map<std::pair<std::string, uint32_t>, std::string> TEXTS{
@TEXTS@};
struct CLog
{
  template<typename... A>
  static void Log(int, std::string_view f, const A&... a)
  {
    std::lock_guard l(W().lock);
    W().log.push_back(std::vformat(f, std::make_format_args(a...)));
  }
};
constexpr int LOGINFO = 1;
struct StringUtils
{
  static void Replace(std::string& s, const std::string& a, const std::string& b)
  {
    for (size_t at = 0; (at = s.find(a, at)) != std::string::npos; at += b.size())
      s.replace(at, a.size(), b);
  }
};
struct CVariant
{
  explicit CVariant(const std::string& s) : text(s) {}
  std::string text;
};
struct CSettings
{
@NAMES@
  std::string GetString(const std::string& id) { std::lock_guard l(W().lock); return W().settings[id]; }
  void SetString(const std::string& id, const std::string& v) { std::lock_guard l(W().lock); W().settings[id] = v; }
  void SetInt(const std::string& id, int v) { SetString(id, std::to_string(v)); }
  void Save() { ++W().saves; }
};
struct CSettingsComponent { std::shared_ptr<CSettings> GetSettings() { return std::make_shared<CSettings>(); } };
struct CApplicationPlayer { bool IsPlayingVideo() const { return W().playing; } };
struct CApplicationComponents { template<typename T> std::shared_ptr<T> GetComponent() { return std::make_shared<T>(); } };
struct CGraphicContext
{
  RenderStereoMode GetStereoMode() const { return W().mode; }
  int GetVideoResolution() const { return 43; }
};
struct CWinSystemBase { CGraphicContext& GetGfxContext() const { static CGraphicContext one; return one; } };
struct CGUIDialogYesNo { bool IsDialogRunning() const { return W().open; } bool IsAutoClosed() const { return W().closed; } };
constexpr int WINDOW_DIALOG_YES_NO = 10100;
struct CGUIWindowManager { template<typename T> T* GetWindow(int) { static T one; return &one; } };
struct CGUIComponent { CGUIWindowManager& GetWindowManager() { static CGUIWindowManager one; return one; } };
struct CLocalizeStrings
{
  std::string Get(uint32_t id) const { const auto t = TEXTS.find({W().language, id}); return t == TEXTS.end() ? "" : t->second; }
};
struct CResourcesComponent { const CLocalizeStrings& GetLocalizeStrings() { static CLocalizeStrings one; return one; } };
struct CJobManager { void Submit(std::function<void()> f) { W().jobs.emplace_back(f); } };
constexpr uint32_t TMSG_SETVIDEORESOLUTION = 14;
struct CApplicationMessenger
{
  void PostMsg(uint32_t m, int res, int force) { if (m == TMSG_SETVIDEORESOLUTION && res == 43 && force == 1) ++W().set; }
};
struct CServiceBroker
{
  static CApplicationComponents& GetAppComponents() { static CApplicationComponents one; return one; }
  static CWinSystemBase* GetWinSystem() { static CWinSystemBase one; return &one; }
  static CGUIComponent* GetGUI() { static CGUIComponent one; return &one; }
  static CResourcesComponent& GetResourcesComponent() { static CResourcesComponent one; return one; }
  static CSettingsComponent* GetSettingsComponent() { static CSettingsComponent one; return &one; }
  static CJobManager* GetJobManager() { static CJobManager one; return &one; }
  static CApplicationMessenger* GetAppMessenger() { static CApplicationMessenger one; return &one; }
};
struct CApplication { bool IsStopping() const { return W().stopping; } };
inline CApplication g_application;
namespace KODI::MESSAGING::HELPERS
{
enum class DialogResponse { CHOICE_CANCELLED, CHOICE_YES, CHOICE_NO };
DialogResponse ShowYesNoDialogText(CVariant heading, CVariant text, CVariant no, CVariant yes, uint32_t closes);
}
namespace PROJECTOR
{
inline CanStereo CanSwitchToStereo() { return W().can; }
}
'''.replace('@TEXTS@', ',\n'.join('    ' + t for t in texts)).replace(
    '@NAMES@', '\n'.join(f'  static constexpr auto {n} = "{i}";' for n, i in sorted(names.items()))), encoding='utf-8')
