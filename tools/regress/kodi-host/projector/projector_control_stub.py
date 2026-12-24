#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""projector_control_stub.py: what xbmc/network/ProjectorControl.cpp takes of Kodi, as small as it can be, so that it is
built as it is and run with no Kodi: the settings (their names from Settings.h, their defaults from settings.xml), the
messages (a queue that projector_control_cli.cpp empties, as the thread of the application does), the notices and the
questions (written down, and answered as the test says), a thread, an event and a file.

usage: projector_control_stub.py <Kodi tree> <folder>: writes <folder>/kodi_stub.h and a header of each name
"""
import pathlib
import re
import sys

tree, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
source = (tree / 'xbmc/settings/Settings.h').read_text(encoding='utf-8')
names = dict(re.findall(r'static constexpr auto (SETTING_VIDEOSCREEN_HADESPROJECTOR\w*)\s*=\s*"([^"]+)";', source))
xml = (tree / 'system/settings/settings.xml').read_text(encoding='utf-8')
defaults = {}
for sid in names.values():
    m = re.search(r'<setting id="%s" type="(\w+)"[^>]*>(.*?)</setting>' % re.escape(sid), xml, re.S)
    if m and m.group(1) != 'action':
        d = re.search(r'<default>(.*?)</default>', m.group(2))
        defaults[sid] = d.group(1) if d else ''
assert len(names) > 25 and len(defaults) > 20, (len(names), len(defaults))

HEADERS = '''ServiceBroker.h application/ApplicationComponents.h application/ApplicationPlayer.h dialogs/GUIDialogKaiToast.h
dialogs/GUIDialogProgress.h filesystem/File.h guilib/GUIComponent.h guilib/GUIWindowManager.h guilib/WindowIDs.h
guilib/GUIUtils.h messaging/ApplicationMessenger.h messaging/helpers/DialogHelper.h messaging/helpers/DialogOKHelper.h
resources/LocalizeStrings.h resources/ResourcesComponent.h settings/Settings.h settings/SettingsComponent.h
settings/lib/Setting.h settings/lib/SettingsManager.h settings/lib/ISettingCallback.h settings/lib/SettingDefinitions.h
threads/CriticalSection.h threads/Event.h threads/Thread.h utils/Digest.h utils/StringUtils.h utils/Variant.h
utils/log.h'''.split()
for h in HEADERS:
    p = out / h
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text('#pragma once\n#include "kodi_stub.h"\n', encoding='utf-8')

(out / 'kodi_stub.h').write_text('''#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

// ---- what the test sees
struct StubWorld
{
  std::mutex lock;
  std::map<std::string, std::string> settings;
  std::list<std::pair<uint32_t, void*>> messages;
  std::condition_variable posted;
  std::string folder;
  std::atomic<bool> playing{false};
  std::atomic<int> answer{0}; //!< what the user says to a question: 1 yes, -1 no, 0 nothing
  void Say(const std::string& line)
  {
    std::lock_guard l(lock);
    std::printf("%s\\n", line.c_str());
    std::fflush(stdout);
  }
};
StubWorld& World();

using CCriticalSection = std::recursive_mutex;
constexpr int LOGDEBUG = 0, LOGINFO = 1, LOGWARNING = 2, LOGERROR = 3;
struct StringUtils
{
  template<typename... A>
  static std::string Format(std::string_view f, const A&... a)
  {
    return std::vformat(f, std::make_format_args(a...));
  }
  static void Trim(std::string& s)
  {
    const char* w = " \\t\\r\\n";
    s.erase(0, s.find_first_not_of(w) == std::string::npos ? s.size() : s.find_first_not_of(w));
    s.erase(s.find_last_not_of(w) == std::string::npos ? 0 : s.find_last_not_of(w) + 1);
  }
  static void Replace(std::string& s, const std::string& a, const std::string& b)
  {
    for (size_t at = 0; (at = s.find(a, at)) != std::string::npos; at += b.size())
      s.replace(at, a.size(), b);
  }
  static std::vector<std::string> Split(const std::string& s, const std::string& by)
  {
    std::vector<std::string> parts;
    size_t from = 0;
    for (size_t at; (at = s.find(by, from)) != std::string::npos; from = at + by.size())
      parts.push_back(s.substr(from, at - from));
    parts.push_back(s.substr(from));
    return parts;
  }
};
struct CLog
{
  template<typename... A>
  static void Log(int level, std::string_view f, const A&... a)
  {
    World().Say((level == LOGDEBUG ? "DEBUG " : "LOG ") + StringUtils::Format(f, a...));
  }
};
class CEvent
{
public:
  void Set()
  {
    std::lock_guard l(m_lock);
    m_set = true;
    m_cond.notify_all();
  }
  void Reset()
  {
    std::lock_guard l(m_lock);
    m_set = false;
  }
  void Wait()
  {
    std::unique_lock l(m_lock);
    m_cond.wait(l, [this] { return m_set; });
    m_set = false;
  }
  template<typename R, typename P>
  bool Wait(std::chrono::duration<R, P> d)
  {
    std::unique_lock l(m_lock);
    const bool set = m_cond.wait_for(l, d, [this] { return m_set; });
    m_set = false;
    return set;
  }

private:
  std::mutex m_lock;
  std::condition_variable m_cond;
  bool m_set = false;
};
class CThread
{
public:
  explicit CThread(const char*) {}
  virtual ~CThread() = default;
  void Create() { m_thread = std::thread([this] { Process(); }); }
  void StopThread(bool)
  {
    m_bStop = true;
    if (m_thread.joinable())
      m_thread.join();
  }

protected:
  virtual void Process() = 0;
  std::atomic<bool> m_bStop{false};

private:
  std::thread m_thread;
};
struct CVariant
{
  CVariant() = default;
  explicit CVariant(const std::string& s) : text(s) {}
  std::string text;
};
namespace KODI::UTILITY
{
struct CDigest
{
  enum class Type
  {
    SHA256
  };
  static std::string Calculate(Type, const std::string&) { return std::string(64, '0'); }
};
} // namespace KODI::UTILITY

// ---- the settings
class CSetting
{
public:
  explicit CSetting(std::string id) : m_id(std::move(id)) {}
  virtual ~CSetting() = default;
  const std::string& GetId() const { return m_id; }

private:
  std::string m_id;
};
class CSettingString : public CSetting
{
public:
  using CSetting::CSetting;
  std::string GetValue() const { return value; }
  std::string value;
};
struct IntegerSettingOption
{
  IntegerSettingOption(std::string l, int v) : label(std::move(l)), value(v) {}
  std::string label;
  int value;
};
using IntegerSettingOptions = std::vector<IntegerSettingOption>;
class ISettingCallback
{
public:
  virtual ~ISettingCallback() = default;
  virtual bool OnSettingChanging(const std::shared_ptr<const CSetting>&) { return true; }
  virtual void OnSettingChanged(const std::shared_ptr<const CSetting>&) {}
  virtual void OnSettingAction(const std::shared_ptr<const CSetting>&) {}
};
struct CSettingsManager
{
  void RegisterCallback(ISettingCallback* c, const std::set<std::string>& ids)
  {
    callback = c;
    listens = ids;
  }
  void UnregisterCallback(ISettingCallback*) { callback = nullptr; }
  ISettingCallback* callback = nullptr;
  std::set<std::string> listens;
};
class CSettings
{
public:
@NAMES@
  std::string GetString(const std::string& id) const
  {
    std::lock_guard l(World().lock);
    return World().settings[id];
  }
  int GetInt(const std::string& id) const { return std::atoi(GetString(id).c_str()); }
  double GetNumber(const std::string& id) const { return std::atof(GetString(id).c_str()); }
  bool GetBool(const std::string& id) const { return GetString(id) == "true"; }
  void SetString(const std::string& id, const std::string& value)
  {
    {
      std::lock_guard l(World().lock);
      World().settings[id] = value;
    }
    if (manager.callback && manager.listens.contains(id))
      manager.callback->OnSettingChanged(std::make_shared<CSetting>(id));
  }
  void SetInt(const std::string& id, int value) { SetString(id, std::to_string(value)); }
  CSettingsManager* GetSettingsManager() { return &manager; }
  static std::map<std::string, std::string> Defaults() { return {@DEFAULTS@}; }

private:
  CSettingsManager manager;
};
struct CSettingsComponent
{
  std::shared_ptr<CSettings> GetSettings() { return settings; }
  std::shared_ptr<CSettings> settings = std::make_shared<CSettings>();
};

// ---- the messages, the windows and the questions
enum : uint32_t
{
  TMSG_POWERDOWN = 1,
  TMSG_SUSPEND,
  TMSG_HIBERNATE,
  TMSG_EXECUTE_BUILT_IN,
  TMSG_CALLBACK
};
namespace KODI::MESSAGING
{
struct ThreadMessageCallback
{
  void (*callback)(void*);
  void* userptr;
};
struct CApplicationMessenger
{
  void PostMsg(uint32_t message) { PostMsg(message, -1, -1, nullptr); }
  void PostMsg(uint32_t message, int, int, void* payload, const std::string& = {})
  {
    if (message == TMSG_EXECUTE_BUILT_IN)
      return;
    std::lock_guard l(World().lock);
    World().messages.emplace_back(message, payload);
    World().posted.notify_all();
  }
};
namespace HELPERS
{
enum class DialogResponse
{
  CHOICE_CANCELLED = -1,
  CHOICE_NO,
  CHOICE_YES
};
inline DialogResponse ShowYesNoDialogText(
    const CVariant&, const CVariant& text, const CVariant& = {}, const CVariant& = {}, uint32_t closesAfter = 0)
{
  World().Say("QUESTION " + text.text);
  const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(closesAfter);
  while (World().answer == 0 && std::chrono::steady_clock::now() < until)
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  return World().answer == 1 ? DialogResponse::CHOICE_YES : DialogResponse::CHOICE_NO;
}
inline void ShowOKDialogText(const CVariant&, const CVariant& text)
{
  World().Say("DIALOG " + text.text);
}
} // namespace HELPERS
} // namespace KODI::MESSAGING
struct CGUIDialogKaiToast
{
  enum Kind
  {
    Info,
    Warning
  };
  static void QueueNotification(Kind, const std::string&, const std::string& text, unsigned int)
  {
    World().Say("NOTICE " + text);
  }
};
constexpr int WINDOW_DIALOG_PROGRESS = 1;
struct CGUIDialogProgress
{
  void SetHeading(const CVariant&) {}
  void SetText(const CVariant&) {}
  void SetCanCancel(bool) {}
  void ShowProgressBar(bool) {}
  void SetPercentage(int) {}
  void Open() {}
  void Progress() {}
  void Close() {}
  bool IsCanceled() { return false; }
};
struct CGUIWindowManager
{
  template<typename T>
  T* GetWindow(int)
  {
    return nullptr;
  }
};
struct CGUIComponent
{
  CGUIWindowManager& GetWindowManager() { return windows; }
  CGUIWindowManager windows;
};
struct CGUIUtils
{
  static std::string GetHadesString(uint32_t core, uint32_t) { return std::to_string(core) + " {0} {1} {2}"; }
};
struct CLocalizeStrings
{
  const std::string& GetAddonString(const std::string&, uint32_t)
  {
    static const std::string none;
    return none;
  }
};
struct CResourcesComponent
{
  CLocalizeStrings& GetLocalizeStrings() { return strings; }
  CLocalizeStrings strings;
};
struct CApplicationPlayer
{
  bool IsPlayingVideo() const { return World().playing; }
};
struct CApplicationComponents
{
  template<typename T>
  std::shared_ptr<T> GetComponent()
  {
    return std::make_shared<T>();
  }
};
struct CServiceBroker
{
  static std::shared_ptr<CSettingsComponent> GetSettingsComponent()
  {
    static const auto one = std::make_shared<CSettingsComponent>();
    return one;
  }
  static CApplicationComponents& GetAppComponents()
  {
    static CApplicationComponents one;
    return one;
  }
  static std::shared_ptr<KODI::MESSAGING::CApplicationMessenger> GetAppMessenger()
  {
    static const auto one = std::make_shared<KODI::MESSAGING::CApplicationMessenger>();
    return one;
  }
  static CGUIComponent* GetGUI()
  {
    static CGUIComponent one;
    return &one;
  }
  static CResourcesComponent& GetResourcesComponent()
  {
    static CResourcesComponent one;
    return one;
  }
};

// ---- the files
struct CURL
{
  explicit CURL(std::string p) : path(std::move(p)) {}
  std::string path;
};
namespace XFILE
{
class CFile
{
public:
  static std::string At(const std::string& path)
  {
    return World().folder + "/" + path.substr(path.rfind('/') + 1);
  }
  static bool Exists(const std::string& path) { return std::ifstream(At(path)).good(); }
  static bool Rename(const std::string& a, const std::string& b)
  {
    return std::rename(At(a).c_str(), At(b).c_str()) == 0;
  }
  ssize_t LoadFile(const CURL& url, std::vector<uint8_t>& out)
  {
    std::ifstream f(At(url.path), std::ios::binary);
    out.assign(std::istreambuf_iterator<char>(f), {});
    return static_cast<ssize_t>(out.size());
  }
  bool OpenForWrite(const std::string& path, bool)
  {
    m_out.open(At(path), std::ios::binary | std::ios::trunc);
    return m_out.good();
  }
  ssize_t Write(const void* data, size_t size)
  {
    m_out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    return m_out ? static_cast<ssize_t>(size) : -1;
  }
  void Close() { m_out.close(); }

private:
  std::ofstream m_out;
};
} // namespace XFILE
'''.replace('@NAMES@', '\n'.join(f'  static constexpr auto {n} = "{i}";' for n, i in sorted(names.items())))
   .replace('@DEFAULTS@', ', '.join('{"%s", "%s"}' % (k, v) for k, v in sorted(defaults.items()))), encoding='utf-8')
