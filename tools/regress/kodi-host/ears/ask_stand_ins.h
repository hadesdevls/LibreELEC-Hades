// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// What HadesEars.cpp and WebEars.cpp ask of the rest of Kodi, for ask_test.cpp: a sound output that keeps what it is given
// and takes it twenty times as fast, a player that plays or not, a profile that is a folder of the test, and the jobs.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// ---- the sound output
enum AEDataFormat { AE_FMT_FLOAT };
enum { AE_CH_LAYOUT_2_0 };
struct AEAudioFormat
{
  int m_dataFormat;
  unsigned int m_sampleRate;
  int m_channelLayout;
};
class IAEStream
{
public:
  unsigned int AddData(const uint8_t* const* data, unsigned int offset, unsigned int frames, const void*);
  double GetDelay() const { return 0.0; }
  double GetCacheTime() const { return 0.2; }
};
class IAE
{
public:
  std::shared_ptr<IAEStream> MakeStream(AEAudioFormat&);
};

// ---- the player, the jobs and the settings
class CApplicationPlayer
{
public:
  bool IsPlaying() const { return plays; }
  std::atomic<bool> plays{false};
};
class CApplicationComponents
{
public:
  template<class T>
  std::shared_ptr<T> GetComponent()
  {
    static const auto player = std::make_shared<T>();
    return player;
  }
};
class CJob
{
public:
  enum PRIORITY { PRIORITY_NORMAL };
};
class CJobManager
{
public:
  void Submit(const std::function<void()>& job, CJob::PRIORITY) { job(); }
};
class CSettings
{
public:
  static constexpr auto SETTING_AUDIOOUTPUT_HADESBINAURAL = "audiooutput.hadesbinaural";
  bool GetBool(const std::string&) const { return true; }
};
class CSettingsComponent
{
public:
  CSettings* GetSettings() { return &settings; }
  CSettings settings;
};
class CSetting
{
public:
  std::string GetId() const { return {}; }
};
class CServiceBroker
{
public:
  static IAE* GetActiveAE()
  {
    static IAE engine;
    return &engine;
  }
  static CApplicationComponents& GetAppComponents()
  {
    static CApplicationComponents components;
    return components;
  }
  static CJobManager* GetJobManager()
  {
    static CJobManager jobs;
    return &jobs;
  }
  static CSettingsComponent* GetSettingsComponent()
  {
    static CSettingsComponent settings;
    return &settings;
  }
};

// ---- its threads, with a time of their own
class CThread
{
public:
  explicit CThread(const char*) {}
  virtual ~CThread() = default;

protected:
  void Create()
  {
    m_thread = std::thread(
        [this]
        {
          while (!m_ready)
            std::this_thread::yield();
          Process();
        });
    m_ready = true;
  }
  void StopThread()
  {
    m_bStop = true;
    if (m_thread.joinable())
      m_thread.join();
  }
  static void Sleep(std::chrono::milliseconds time) { std::this_thread::sleep_for(time / 10); }
  virtual void Process() = 0;
  std::atomic<bool> m_bStop{false};

private:
  std::atomic<bool> m_ready{false};
  std::thread m_thread;
};

// ---- files, names and what is written down
namespace XFILE
{
constexpr unsigned int READ_NO_CACHE = 1;
class CFile // (that of the TV is chosen in its window: here a phone brings it)
{
public:
  bool Open(const std::string&, unsigned int) { return false; }
  int64_t GetLength() const { return 0; }
  int64_t Seek(int64_t) { return -1; }
  int64_t Read(void*, size_t) { return -1; }
};
} // namespace XFILE
class CSpecialProtocol
{
public:
  static std::string TranslatePath(const std::string&) { return profile; }
  static inline std::string profile;
};
class URIUtils
{
public:
  static std::string GetFileName(const std::string& path) { return path.substr(path.rfind('/') + 1); }
};
class StringUtils
{
public:
  static bool EndsWithNoCase(const std::string& text, std::string_view end) { return text.ends_with(end); }
};
constexpr int LOGINFO = 1;
constexpr int LOGWARNING = 2;
class CLog
{
public:
  template<class... Args>
  static void Log(int, Args&&...)
  {
  }
};
namespace AE::SOUND::MENU
{
std::string Label(uint32_t id);
template<class Value>
std::string Label(uint32_t id, const Value& value)
{
  if constexpr (std::is_convertible_v<Value, std::string>)
    return Label(id) + ":" + std::string(value);
  else
    return Label(id) + ":" + std::to_string(value);
}
bool UserNow();
void TellNotSaved(const std::string& file);
} // namespace AE::SOUND::MENU
namespace AE::EARS
{
class CGUIDialogHadesEars
{
public:
  static void Ask() {}
};
} // namespace AE::EARS
