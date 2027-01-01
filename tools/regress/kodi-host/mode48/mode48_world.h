// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades (2.0): host test of "Try 48 Hz on this display" (mode48_choice.cpp): the Kodi around the real
// windowing/Resolution.cpp and windowing/Mode48Trial.cpp of the tree, and around the functions of CDisplaySettings and
// CGraphicContext that prep.py takes whole from the tree (extracted.cpp). Each header of Kodi that they include and
// this stands in for is a line of prep.py's inc/ that includes this file; what the world does (the display and its
// modes, the driver, the question) is in mode48_choice.cpp.
#pragma once

#include "gc_flags.h"
#include "windowing/Mode48.h"
#include "windowing/Resolution.h"
#include "windowing/VideoSizeMode.h"
#include "windowing/WholeMultiple.h"

#include <cstdint>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <fmt/format.h>
#include <sys/types.h>

// ------------------------------------------------------------------------------------------------- the log
enum
{
  LOGDEBUG,
  LOGINFO,
  LOGWARNING,
  LOGERROR,
  LOGFATAL,
  LOGNONE
};
struct TestLogLines
{
  std::mutex lock;
  std::vector<std::pair<int, std::string>> lines;
};
inline TestLogLines& TestLog()
{
  static TestLogLines l;
  return l;
}
template<typename T>
decltype(auto) TestLogArg(T&& t)
{
  if constexpr (std::is_enum_v<std::decay_t<T>>)
    return static_cast<int>(t);
  else
    return std::forward<T>(t);
}
template<typename... Args>
std::string TestFormat(fmt::string_view f, Args&&... args)
{
  return [&](auto&&... a) { return fmt::vformat(f, fmt::make_format_args(a...)); }(
             TestLogArg(std::forward<Args>(args))...);
}
class CLog
{
public:
  static void Put(int level, std::string text)
  {
    std::lock_guard<std::mutex> lock(TestLog().lock);
    TestLog().lines.emplace_back(level, std::move(text));
  }
  template<typename... Args>
  static void Log(int level, fmt::string_view f, Args&&... args)
  {
    Put(level, TestFormat(f, std::forward<Args>(args)...));
  }
  template<typename... Args>
  static void LogF_(int level, const char* fn, fmt::string_view f, Args&&... args)
  {
    Put(level, std::string(fn) + ": " + TestFormat(f, std::forward<Args>(args)...));
  }
};
#define LogF(level, format, ...) LogF_((level), __FUNCTION__, (format), ##__VA_ARGS__)

// ------------------------------------------------------------------------------------------------- utils
class StringUtils
{
public:
  template<typename... Args>
  static std::string Format(fmt::string_view f, Args&&... args)
  {
    return TestFormat(f, std::forward<Args>(args)...);
  }
  static std::string Mid(const std::string& str, size_t first, size_t count = std::string::npos)
  {
    if (first + count > str.size())
      count = str.size() - first;
    if (first > str.size())
      return std::string();
    return str.substr(first, count);
  }
  static int Replace(std::string& str, const std::string& oldStr, const std::string& newStr)
  {
    if (oldStr.empty())
      return 0;
    int n = 0;
    for (size_t at = str.find(oldStr); at != std::string::npos; at = str.find(oldStr, at + newStr.size()))
    {
      str.replace(at, oldStr.size(), newStr);
      ++n;
    }
    return n;
  }
};

class CVariant
{
public:
  CVariant() = default;
  CVariant(std::string s) : m_text(std::move(s)), m_null(false) {}
  CVariant(const char* s) : m_text(s), m_null(false) {}
  const std::string& asString() const { return m_text; }
  bool isNull() const { return m_null; }

private:
  std::string m_text;
  bool m_null{true};
};

namespace KODI::UTILITY
{
class CDigest
{
public:
  enum class Type
  {
    MD5,
    SHA1,
    SHA256,
    SHA512
  };
  //! (a stand-in: 64 hex digits of FNV-1a, enough to tell the displays of the test apart)
  static std::string Calculate(Type, const void* data, std::size_t size);
};
} // namespace KODI::UTILITY

namespace XFILE
{
constexpr unsigned int READ_TRUNCATED = 0x01;

//! The files of the test, in memory (mode48_choice.cpp)
class CFile
{
public:
  static bool Exists(const std::string& path, bool useCache = true);
  static bool Delete(const std::string& path);
  static bool Rename(const std::string& from, const std::string& to);
  bool Open(const std::string& path, unsigned int flags);
  int64_t GetLength();
  ssize_t Read(void* data, size_t size);
  bool OpenForWrite(const std::string& path, bool overwrite = false);
  ssize_t Write(const void* data, size_t size);
  void Close();

private:
  std::string m_path;
  bool m_open{false};
  size_t m_at{0};
};
} // namespace XFILE

// ------------------------------------------------------------------------------------------------- settings
struct RefreshOverride
{
  float fpsmin;
  float fpsmax;
  float refreshmin;
  float refreshmax;
  bool fallback;
};
class CAdvancedSettings
{
public:
  std::vector<RefreshOverride> m_videoAdjustRefreshOverrides;
  bool m_fullScreen{true};
};
//! Each setting that the code under test reads (any other is a failure of the test, which ends); how often each is
//! read is counted
class CSettings
{
public:
  static constexpr auto SETTING_VIDEOSCREEN_WHITELIST = "videoscreen.whitelist";
  static constexpr auto SETTING_VIDEOSCREEN_HADESVRRVIDEOMODE = "videoscreen.hadesvrrvideomode";
  static constexpr auto SETTING_VIDEOSCREEN_HADESTRY48HZ = "videoscreen.hadestry48hz";
  bool GetBool(const std::string& id) const;
  int GetInt(const std::string& id) const;
  std::vector<CVariant> GetList(const std::string& id) const;
  const void* GetSetting(const std::string& id) const;

  std::map<std::string, bool> bools;
  std::map<std::string, int> ints;
  std::vector<std::string> whitelist;
  mutable std::map<std::string, int> reads;
};
class CSettingsComponent
{
public:
  std::shared_ptr<CSettings> GetSettings() const { return m_settings; }
  std::shared_ptr<CAdvancedSettings> GetAdvancedSettings() const { return m_advanced; }
  std::shared_ptr<CSettings> m_settings = std::make_shared<CSettings>();
  std::shared_ptr<CAdvancedSettings> m_advanced = std::make_shared<CAdvancedSettings>();
};

// ------------------------------------------------------------------------------------------------- display settings
//! CDisplaySettings: the list of resolutions and its functions as the tree has them (extracted.cpp)
class CDisplaySettings
{
public:
  static CDisplaySettings& GetInstance();

  RESOLUTION GetCurrentResolution() const { return m_currentResolution; }
  const RESOLUTION_INFO& GetResolutionInfo(size_t index) const;
  const RESOLUTION_INFO& GetResolutionInfo(RESOLUTION resolution) const;
  RESOLUTION_INFO& GetResolutionInfo(size_t index);
  RESOLUTION_INFO& GetResolutionInfo(RESOLUTION resolution);
  size_t ResolutionInfoSize() const;
  RESOLUTION AddDoubled(const RESOLUTION_INFO& info,
                        const std::string& question,
                        RESOLUTION fallback,
                        RESOLUTION start,
                        RESOLUTION current);
  static bool IsDoubled(RESOLUTION res);
  bool IsLiveDoubled(RESOLUTION res) const;
  RESOLUTION DoubledFallback(RESOLUTION res) const;
  RESOLUTION DoubledStart(RESOLUTION res) const;
  RESOLUTION GetResFromString(const std::string& strResolution) const
  {
    return GetResolutionFromString(strResolution);
  }
  std::string GetStringFromRes(const RESOLUTION resolution, float refreshrate = 0.0f) const
  {
    return GetStringFromResolution(resolution, refreshrate);
  }
  static RESOLUTION GetResolutionFromString(const std::string& strResolution);
  static std::string GetStringFromResolution(RESOLUTION resolution, float refreshrate = 0.0f);
  static RESOLUTION FindBestMatchingResolution(const std::map<RESOLUTION, RESOLUTION_INFO>& resolutionInfos,
                                               int width,
                                               int height,
                                               float refreshrate,
                                               unsigned int flags);

  //! The test's: the list made of the modes of a display, as CWinSystemGbm::MakeResolutions() makes it at a start
  //! and CDisplaySettings::ReplaceCustomResolutions() takes it (mode48_choice.cpp)
  void Replace(const std::vector<RESOLUTION_INFO>& resolutions, size_t desktop);

  RESOLUTION m_currentResolution{RES_DESKTOP};
  std::vector<RESOLUTION_INFO> m_resolutions = std::vector<RESOLUTION_INFO>(RES_CUSTOM);
  KODI::WINDOWING::MODE48::CDoubledModes<RESOLUTION_INFO> m_doubled;
  mutable std::recursive_mutex m_critical;
};

// ------------------------------------------------------------------------------------------------- graphic context
class CGraphicContext
{
public:
  RESOLUTION GetVideoResolution() const { return m_Resolution; }
  //! (CGraphicContext::ResInfo() without a 3D output, which leaves the resolution as it is)
  //! (counted: a mode made for a video asked before the choice of "Try 48 Hz on this display" read its setting, as
  //! a place that walks the modes and met one would ask it, mode48_choice.cpp)
  const RESOLUTION_INFO GetResInfo(RESOLUTION res) const;
  //! the tree's (extracted.cpp: AllowedResolutionsOfTree()), counted
  void GetAllowedResolutions(std::vector<RESOLUTION>& res);
  void AllowedResolutionsOfTree(std::vector<RESOLUTION>& res);
  bool IsValidResolution(RESOLUTION res);
  //! only GetMaxAllowedScreenResolution() asks, which the choice never calls
  bool IsFullScreenRoot() const { return false; }
  //! CGraphicContext::SetVideoResolution() and SetVideoResolutionInternal() on the thread of the application, as
  //! the tree has them (mode48_choice.cpp; mode48_src.py reads them in the tree)
  void SetVideoResolution(RESOLUTION res, bool forceUpdate);

  RESOLUTION m_Resolution{RES_DESKTOP};
};

// ------------------------------------------------------------------------------------------------- window system
class CWinSystemBase
{
public:
  virtual ~CWinSystemBase() = default;
  CGraphicContext& GetGfxContext() const;
  virtual bool TakeVideoAtOwnRate(float fps,
                                  bool is3D,
                                  bool nativeDV,
                                  bool progressive,
                                  KODI::WINDOWING::WholeMultipleVideo video,
                                  RESOLUTION& gui,
                                  bool automatic,
                                  RESOLUTION sized) = 0;
  virtual void ForgetVideoAtOwnRate() = 0;
  virtual int64_t ResolutionClockKHz(RESOLUTION res) const = 0;
  virtual KODI::WINDOWING::VIDEO_SIZE::VrrLink VideoModeLink() const = 0;
  virtual bool DoubledMode(RESOLUTION base, bool ntsc, RESOLUTION_INFO& made) const = 0;
  virtual int DoubledModeOutcome() const = 0;
  virtual bool StereoIsTold(RESOLUTION res) const = 0;
  bool TakesDVTiming(const RESOLUTION_INFO&) const { return true; } // (output/dvraster_test.cpp has it)
  float VideoModeRate(float fps) { return fps; } // (output/converter_flow_test.cpp has it)
};
namespace KODI::WINDOWING::GBM
{
class CWinSystemGbm : public CWinSystemBase
{
public:
  KODI::WINDOWING::WholeMultipleDepthFact HdrDepthInMode(const RESOLUTION_INFO&) const { return {}; }
};
} // namespace KODI::WINDOWING::GBM

// ------------------------------------------------------------------------------------------------- the rest
class CApplication
{
public:
  bool IsStopping() const { return false; }
};
extern CApplication g_application;

class CGUIDialogYesNo
{
public:
  bool IsDialogRunning() const;
};
class CGUIWindowManager
{
public:
  template<typename T>
  T* GetWindow(int) const
  {
    static T window;
    return &window;
  }
};
class CGUIComponent
{
public:
  CGUIWindowManager& GetWindowManager() { return m_windowManager; }

private:
  CGUIWindowManager m_windowManager;
};
class CGUIUtils
{
public:
  //! the string of en_gb of the tree (mode48_choice.cpp)
  static std::string GetHadesString(uint32_t coreId, uint32_t estuaryId);
};
//! A notification at the corner of the screen: what it said (mode48_choice.cpp)
class CGUIDialogKaiToast
{
public:
  enum eMessageType
  {
    Info,
    Warning,
    Error
  };
  static void QueueNotification(eMessageType type, const std::string& caption, const std::string& description);
};
//! The strings of Kodi, of en_gb of the tree (mode48_choice.cpp)
class CLocalizeStrings
{
public:
  std::string Get(uint32_t id) const;
};
class CResourcesComponent
{
public:
  CLocalizeStrings& GetLocalizeStrings() { return m_strings; }

private:
  CLocalizeStrings m_strings;
};
class CJobManager
{
public:
  //! kept, and run when the test says (mode48_choice.cpp)
  unsigned int Submit(std::function<void()> job);
};

namespace KODI::MESSAGING::HELPERS
{
enum class DialogResponse : int
{
  CHOICE_CANCELLED,
  CHOICE_YES,
  CHOICE_NO,
  CHOICE_CUSTOM,
};
//! as the test says (mode48_choice.cpp)
DialogResponse ShowYesNoDialogText(CVariant heading,
                                   CVariant text,
                                   CVariant noLabel = CVariant(),
                                   CVariant yesLabel = CVariant(),
                                   uint32_t autoCloseTimeout = 0);
} // namespace KODI::MESSAGING::HELPERS

class CServiceBroker
{
public:
  static CWinSystemBase* GetWinSystem();
  static std::shared_ptr<CSettingsComponent> GetSettingsComponent();
  static CGUIComponent* GetGUI();
  static std::shared_ptr<CJobManager> GetJobManager();
  static CResourcesComponent& GetResourcesComponent();
};
