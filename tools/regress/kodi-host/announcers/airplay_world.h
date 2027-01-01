// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// airplay_world.h: what the AirPlay server takes of the rest of Kodi, for airplay_threads_test.cpp: its photos, the
// volume and the settings, as little of each as starting and stopping it uses. The threads and the announcements are
// Kodi's own (build.sh).
#pragma once

#include "interfaces/AnnouncementManager.h"
#include "threads/CriticalSection.h"
#include "threads/Event.h"
#include "threads/SystemClock.h"
#include "utils/Variant.h"
#include "utils/log.h"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <unistd.h>

using SOCKET = int;
#define INVALID_SOCKET (-1)

//! What the test stops at, and what it counts
struct World
{
  std::function<void()> onPhotos; //!< the photos of before are looked for
  std::function<void()> onRequest; //!< a request came
  std::function<void()> onStart; //!< the thread of the server begins
  std::atomic<int> requests{0};
  std::atomic<int> volumes{0}; //!< the times that the volume was asked for
};
extern World world;

std::vector<SOCKET> CreateTCPServerSocket(int port, bool local, int backlog, const char* name);

class CFileItem
{
public:
  bool IsFolder() const { return false; }
  std::string GetLabel() const { return {}; }
  std::string GetPath() const { return {}; }
};
using CFileItemPtr = std::shared_ptr<CFileItem>;
class CFileItemList
{
public:
  int Size() const { return 0; }
  CFileItemPtr operator[](int) const { return {}; }
};
namespace XFILE
{
enum { DIR_FLAG_NO_FILE_DIRS };
struct CDirectory
{
  static bool GetDirectory(const std::string&, CFileItemList&, const std::string&, int)
  {
    if (world.onPhotos)
      world.onPhotos();
    return true;
  }
};
struct CFile
{
  static bool Delete(const std::string&) { return true; }
};
} // namespace XFILE
namespace KODI::PLAYLIST
{
enum class Id { TYPE_NONE = -1, TYPE_PICTURE = 2 };
inline bool operator!=(const CVariant& a, int b) { return a.asInteger() != b; }
} // namespace KODI::PLAYLIST
namespace KODI::MESSAGING
{
struct CApplicationMessenger
{
  struct CStopScope
  {
    explicit CStopScope(CEvent&)
    {
      if (world.onStart)
        world.onStart();
    }
  };
};
} // namespace KODI::MESSAGING

struct CApplicationVolumeHandling
{
  float GetVolumePercent() const { return ++world.volumes, 50.0f; }
  void SetVolume(float) {}
};
struct CApplicationComponents
{
  template<typename T>
  std::shared_ptr<T> GetComponent() const { return std::make_shared<T>(); }
};
struct CSettings
{
  static constexpr auto SETTING_SERVICES_AIRPLAYVOLUMECONTROL = "volume";
  bool GetBool(const std::string&) const { return true; }
};
struct CSettingsComponent
{
  std::shared_ptr<CSettings> GetSettings() const { return std::make_shared<CSettings>(); }
};
class CServiceBroker
{
public:
  static std::shared_ptr<ANNOUNCEMENT::CAnnouncementManager>& Announcements()
  {
    static std::shared_ptr<ANNOUNCEMENT::CAnnouncementManager> announcements;
    return announcements;
  }
  static std::shared_ptr<ANNOUNCEMENT::CAnnouncementManager> GetAnnouncementManager() { return Announcements(); }
  static CApplicationComponents& GetAppComponents()
  {
    static CApplicationComponents components;
    return components;
  }
  static std::shared_ptr<CSettingsComponent> GetSettingsComponent() { return std::make_shared<CSettingsComponent>(); }
  static CLog GetLogging() { return {}; }
};
