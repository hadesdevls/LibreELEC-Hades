// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// world.h: what Kodi's player on a UPnP renderer uses of the rest of Kodi, made here. Its threads, its events and its
// clock are Kodi's own, and the types of Platinum too; Platinum's controller is a renderer in renderer_test.cpp.
#pragma once

#include "threads/CriticalSection.h"
#include "threads/Event.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <Platinum/Source/Devices/MediaServer/PltMediaItem.h>

#define LOGDEBUG 0
#define LOGWARNING 3
#define LOGERROR 4

struct Log
{
  static inline std::atomic<int> errors{0};
  void error(const char*, const auto&...) { ++errors; }
  void warn(const char*, const auto&...) {}
  void info(const char*, const auto&...) {}
  void debug(const char*, const auto&...) {}
};
using Logger = std::shared_ptr<Log>;
struct CLog
{
  static void Log(int, const auto&...) {}
  Logger GetLogger(const std::string&) { return std::make_shared<::Log>(); }
};
struct StringUtils
{
  static std::string Format(const char* s, const auto&...) { return s; }
  static bool StartsWithNoCase(std::string_view s, std::string_view start)
  {
    return s.size() >= start.size() && std::equal(start.begin(), start.end(), s.begin(),
                                                  [](char a, char b) { return std::tolower(a) == std::tolower(b); });
  }
};

struct CFileItem
{
  std::string path;
  bool video{false};
  const std::string& GetPath() const { return path; }
};
namespace KODI
{
namespace VIDEO
{
inline bool IsVideoDb(const CFileItem&) { return false; }
inline bool IsVideo(const CFileItem& i) { return i.video; }
} // namespace VIDEO
namespace MUSIC
{
inline bool IsMusicDb(const CFileItem&) { return false; }
inline bool IsAudio(const CFileItem& i) { return !i.video; }
} // namespace MUSIC
namespace MESSAGING::HELPERS
{
enum class DialogResponse
{
  CHOICE_YES,
  CHOICE_NO
};
inline DialogResponse ShowYesNoDialogText(int, int) { return DialogResponse::CHOICE_YES; }
} // namespace MESSAGING::HELPERS
} // namespace KODI

// ---- the playlists folder (Util.cpp)
struct URIUtils
{
  static void AddSlashAtEnd(std::string& path)
  {
    if (!path.empty() && path.back() != '/')
      path += '/';
  }
  static std::string AddFileToFolder(std::string folder, const std::string& file)
  {
    AddSlashAtEnd(folder);
    return folder + file;
  }
};
#include "media/MediaSection.h"
struct CUtil
{
  static std::string PlaylistsPathOf(KODI::MEDIA::MediaSection section);
  static bool IsInPlaylistsFolder(const std::string& path, KODI::MEDIA::MediaSection section);
};

struct CSettings
{
  static constexpr const char* SETTING_SERVICES_UPNPPLAYERVOLUMESYNC = "";
  static constexpr const char* SETTING_SYSTEM_PLAYLISTSPATH = "";
  bool GetBool(const char*) { return true; }
  std::string GetString(const char*) { return playlists; }
  static inline std::string playlists;
};
struct Settings
{
  CSettings* GetSettings()
  {
    static CSettings s;
    return &s;
  }
};
struct CPlayerOptions
{
  double starttime{0};
};
struct IPlayerCallback
{
  virtual ~IPlayerCallback() = default;
  virtual void OnPlayBackEnded() = 0;
  virtual void OnPlayBackStarted(const CFileItem&) = 0;
  virtual void OnAVStarted(const CFileItem&) {}
  virtual void OnPlayBackPaused() {}
  virtual void OnPlayBackResumed() {}
  virtual void OnPlayBackStopped() = 0;
  virtual void OnQueueNextItem() = 0;
};
constexpr int ACTION_STOP = 13;
struct CAction
{
  int id;
  int GetID() const { return id; }
};
struct IPlayer
{
  explicit IPlayer(IPlayerCallback& c) : m_callback(c) {}
  virtual ~IPlayer() = default;
  virtual bool OpenFile(const CFileItem&, const CPlayerOptions&) = 0;
  virtual bool QueueNextFile(const CFileItem&) = 0;
  virtual bool CloseFile(bool) = 0;
  virtual bool IsPlaying() const = 0;
  virtual void Pause() = 0;
  virtual bool HasVideo() const = 0;
  virtual bool HasAudio() const = 0;
  virtual void Seek(bool, bool, bool) = 0;
  virtual void SeekPercentage(float) = 0;
  virtual void SetVolume(float) = 0;
  virtual int SeekChapter(int) = 0;
  virtual void SeekTime(int64_t) = 0;
  virtual void SetSpeed(float) = 0;
  virtual bool IsCaching() const = 0;
  virtual int GetCacheLevel() const = 0;
  virtual bool OnAction(const CAction&) = 0;
  IPlayerCallback& m_callback;
};
struct CDataCacheCore
{
  static CDataCacheCore& GetInstance()
  {
    static CDataCacheCore core;
    return core;
  }
  std::atomic<float> speed{1.0f};
  float GetSpeed() const { return speed; }
  void SetSpeed(float, float s) { speed = s; }
  void SetPlayTimes(int64_t, int64_t, int64_t, int64_t) {}
  void SeekFinished(int) {}
  void Reset() {}
  void ResetForPlayer(void*) {}
};

// (a CThread with what the player uses of it)
class CThread
{
public:
  explicit CThread(const char*) {}
  virtual ~CThread() { StopThread(true); }
  void Create()
  {
    m_running = true;
    m_thread = std::thread(
        [this]
        {
          Process();
          OnExit();
          m_running = false;
        });
  }
  bool IsRunning() const { return m_running; }
  virtual void StopThread(bool = true)
  {
    m_bStop = true;
    m_stop.Set();
    if (m_thread.joinable() && m_thread.get_id() != std::this_thread::get_id())
      m_thread.join();
  }
  void Sleep(std::chrono::milliseconds t) { m_stop.Wait(t); }

protected:
  virtual void Process() {}
  virtual void OnExit() {}
  std::atomic<bool> m_bStop{false};

private:
  std::atomic<bool> m_running{false};
  CEvent m_stop{true};
  std::thread m_thread;
};

struct CThumbLoader
{
  virtual ~CThumbLoader() = default;
};
struct CVideoThumbLoader : CThumbLoader
{
};
struct CMusicThumbLoader : CThumbLoader
{
};

class PLT_MediaController;
namespace UPNP
{
class CUPnP
{
public:
  static CUPnP* GetInstance()
  {
    static CUPnP upnp;
    return &upnp;
  }
  static void* GetServer() { return nullptr; }
  static void RegisterUserdata(void* ptr);
  static void UnregisterUserdata(void* ptr);
  PLT_MediaController* m_MediaController{nullptr};
};
enum EMediaControllerQuirks
{
  EMEDIACONTROLLERQUIRKS_NONE = 0,
  EMEDIACONTROLLERQUIRKS_X_MKV = 1
};
inline EMediaControllerQuirks GetMediaControllerQuirks(const void*) { return EMEDIACONTROLLERQUIRKS_NONE; }
constexpr int UPnPPlayer = 1;
PLT_MediaObject* BuildObject(CFileItem& item, NPT_String& path, bool, NPT_Reference<CThumbLoader>&, void*, void*, int);
} // namespace UPNP

// ---- the busy dialog: the class of GUIDialogBusy.h with a dialog that shows, or none (no interface)
struct CFrameMoveGuardExit
{
  CFrameMoveGuardExit() {}
};
constexpr int WINDOW_DIALOG_BUSY = 10138;
class CGUIDialogBusy
{
public:
  static bool WaitOnEvent(CEvent& event, unsigned int displaytime = 100, bool allowCancel = true);
  enum class WaitResult
  {
    COMPLETED,
    CANCELLED,
    TIMED_OUT
  };
  static WaitResult WaitOnEventFor(CEvent& event,
                                   std::chrono::milliseconds timeout,
                                   unsigned int displaytime = 100,
                                   bool allowCancel = true);
  static WaitResult DoWaitOnEvent(CEvent& event,
                                  unsigned int displaytime,
                                  bool allowCancel,
                                  std::optional<std::chrono::milliseconds> timeout);
  void Open() { m_cancelled = false; ++opened; }
  void Close(bool) { ++closed; }
  void ProcessRenderLoop(bool) { if (render) render(*this); }
  uint32_t m_waiters{0};
  std::atomic<bool> m_cancelled{false};
  static inline CGUIDialogBusy* shown{nullptr};
  static inline std::function<void(CGUIDialogBusy&)> render;
  static inline int opened{0}, closed{0};
};
struct WindowManager
{
  CGUIDialogBusy* GetWindow(int)
  {
    return CGUIDialogBusy::shown;
  }
};
struct Gui
{
  WindowManager& GetWindowManager()
  {
    static WindowManager w;
    return w;
  }
};
struct CServiceBroker
{
  static CLog& GetLogging()
  {
    static CLog l;
    return l;
  }
  static Settings* GetSettingsComponent()
  {
    static Settings s;
    return &s;
  }
  static CDataCacheCore& GetDataCacheCore() { return CDataCacheCore::GetInstance(); }
  static Gui* GetGUI()
  {
    static Gui g;
    return &g;
  }
};
