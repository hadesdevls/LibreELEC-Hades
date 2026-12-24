/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * What Kodi's servers of JSON-RPC ask of the rest of Kodi, no more than they need to be built alone (remote_test.cpp):
 * every header of the list in ../run-hades-web.sh (build_remote) is this one. */
#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <vector>

#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

using SOCKET = int;
#define INVALID_SOCKET (-1)
#define closesocket close
#define __stat64 stat64
#define TMSG_CALLBACK 1

// ---------------------------------------------------------------- the log
enum { LOGDEBUG, LOGINFO, LOGWARNING, LOGERROR, LOGFATAL, LOGWEBSERVER };

template<typename T>
auto Sayable(const T& value)
{
  if constexpr (std::is_enum_v<T>)
    return static_cast<int>(value);
  else
    return value;
}

struct CLog
{
  template<typename... Args>
  static void Log(int level, std::string_view format, const Args&... args)
  {
    Say(level, format, Sayable(args)...);
  }
  template<typename... Args>
  static void Say(int level, std::string_view format, Args... args)
  {
    static std::mutex mutex;
    std::lock_guard lock(mutex);
    fprintf(stderr, "%d %s\n", level, std::vformat(format, std::make_format_args(args...)).c_str());
  }
};
struct LogOfOne
{
  template<typename... A> void debug(std::string_view, const A&...) {}
  template<typename... A> void info(std::string_view f, const A&... a) { CLog::Log(LOGINFO, f, a...); }
  template<typename... A> void warn(std::string_view f, const A&... a) { CLog::Log(LOGWARNING, f, a...); }
  template<typename... A> void error(std::string_view f, const A&... a) { CLog::Log(LOGERROR, f, a...); }
  template<typename... A> void critical(std::string_view f, const A&... a) { CLog::Log(LOGFATAL, f, a...); }
};
using Logger = std::shared_ptr<LogOfOne>;

// ---------------------------------------------------------------- texts and files
struct StringUtils
{
  static std::string ToLower(std::string_view s)
  {
    std::string lower(s);
    ToLower(lower);
    return lower;
  }
  static void ToLower(std::string& s) { std::ranges::transform(s, s.begin(), [](unsigned char c) { return tolower(c); }); }
  static int CompareNoCase(const std::string& a, const std::string& b, size_t n = 0)
  {
    return n ? strncasecmp(a.c_str(), b.c_str(), n) : strcasecmp(a.c_str(), b.c_str());
  }
  static bool EqualsNoCase(const std::string& a, const std::string& b) { return !CompareNoCase(a, b); }
  static bool StartsWith(std::string_view a, std::string_view b) { return a.starts_with(b); }
  static bool StartsWithNoCase(std::string_view a, std::string_view b) { return ToLower(a).starts_with(ToLower(b)); }
  static bool EndsWith(std::string_view a, std::string_view b) { return a.ends_with(b); }
  static bool IsNaturalNumber(const std::string& s) { return !s.empty() && s.find_first_not_of("0123456789") == s.npos; }
  static std::string& Trim(std::string& s)
  {
    s.erase(s.find_last_not_of(" \t\r\n") + 1);
    s.erase(0, s.find_first_not_of(" \t\r\n"));
    return s;
  }
  static std::vector<std::string> Split(std::string_view s, std::string_view by, size_t most = 0)
  {
    std::vector<std::string> parts;
    for (size_t at; (at = s.find(by)) != s.npos && (!most || parts.size() + 1 < most); s.remove_prefix(at + by.size()))
      parts.emplace_back(s.substr(0, at));
    parts.emplace_back(s);
    return parts;
  }
  static std::vector<std::string> Split(std::string_view s, char by, size_t most = 0) { return Split(s, std::string_view(&by, 1), most); }
  static std::string Join(const std::vector<std::string>& parts, const std::string& with)
  {
    std::string all;
    for (const std::string& part : parts)
      all += (all.empty() ? "" : with) + part;
    return all;
  }
  template<typename... Args>
  static std::string Format(std::string_view format, Args... args)
  {
    return std::vformat(format, std::make_format_args(args...));
  }
  static std::string FormatV(const char* format, va_list args)
  {
    char text[1024];
    vsnprintf(text, sizeof text, format, args);
    return text;
  }
  static std::string ToHexadecimal(std::string_view s)
  {
    std::string hex;
    for (const unsigned char c : s)
      hex += std::format("{:02x}", c);
    return hex;
  }
};

class CURL
{
public:
  explicit CURL(const std::string& url) : m_url(url) {}
  std::string GetProtocol() const
  {
    const size_t at = m_url.find("://");
    return at == m_url.npos ? "" : m_url.substr(0, at);
  }
  static std::string Encode(const std::string& s) { return s; }

private:
  std::string m_url;
};
struct URIUtils { static std::string GetExtension(const std::string&) { return ""; } };
struct CMime { static std::string GetMimeType(const std::string&) { return ""; } };
struct CUtil { static int GetRandomNumber() { return rand(); } };
struct CCompileInfo { static const char* GetAppName() { return "Kodi"; } };
struct CFileUtils
{
  static bool Exists(const std::string&) { return false; }
  static bool CheckFileAccessAllowed(const std::string&) { return false; }
};
namespace XFILE
{
constexpr unsigned READ_NO_CACHE = 1;
struct CFile
{
  bool Open(const std::string&, unsigned = 0) { return false; }
  bool Exists(const std::string&) { return false; }
  int64_t GetLength() { return 0; }
  int64_t GetPosition() { return 0; }
  int64_t Seek(int64_t) { return 0; }
  ssize_t Read(void*, size_t) { return 0; }
  ssize_t LoadFile(const std::string&, std::vector<uint8_t>&) { return 0; }
  void Close() {}
};
} // namespace XFILE

class CDateTimeSpan
{
public:
  CDateTimeSpan(int d, int h, int m, int s) : m_seconds(((d * 24 + h) * 60 + m) * 60 + s) {}
  int GetSecondsTotal() const { return m_seconds; }

private:
  int m_seconds;
};
class CDateTime
{
public:
  static CDateTime GetCurrentDateTime() { return {}; }
  bool IsValid() const { return false; }
  bool SetFromRFC1123DateTime(const std::string&) { return false; }
  std::string GetAsRFC1123DateTime() const { return ""; }
  CDateTime GetAsUTCDateTime() const { return *this; }
  CDateTime operator+(const CDateTimeSpan&) const { return *this; }
  auto operator<=>(const CDateTime&) const = default;
};

// ---------------------------------------------------------------- threads
using CCriticalSection = std::recursive_mutex;
struct CEvent
{
  explicit CEvent(bool = false) {}
  void Set() {}
  void Reset() {}
};
class CThread
{
public:
  explicit CThread(const char*) {}
  virtual ~CThread() { StopThread(true); }
  void Create(bool) { m_thread = std::thread([this] { Process(); }); }
  void StopThread(bool wait = true)
  {
    m_bStop = true;
    if (wait && m_thread.joinable())
      m_thread.join();
  }
  bool IsRunning() const { return m_thread.joinable(); }
  static void Sleep(std::chrono::milliseconds time) { std::this_thread::sleep_for(time); }

protected:
  virtual void Process() = 0;
  std::atomic<bool> m_bStop{false};

private:
  std::thread m_thread;
};

// ---------------------------------------------------------------- the rest of Kodi
class CVariant;
struct CNetwork
{
  bool GetHostName(std::string& name) const
  {
    name = "Hades-TV";
    return true;
  }
};
std::vector<SOCKET> CreateTCPServerSocket(int port, bool local, int backlog, const char* caller);

namespace JSONRPC
{
constexpr int ReadData = 1, OPERATION_PERMISSION_ALL = 0xffff;
class ITransportLayer;
class IClient;
struct CJSONRPC
{
  static std::string MethodCall(const std::string& in, ITransportLayer* transport, IClient* client);
};
struct CJSONServiceDescription
{
  static void Print(CVariant& result, ITransportLayer* transport, IClient* client);
};
} // namespace JSONRPC

namespace KODI::MESSAGING
{
struct ThreadMessageCallback
{
  void (*callback)(void*);
  void* userptr;
  void (*discard)(void*);
};
struct CApplicationMessenger
{
  struct CStopScope
  {
    explicit CStopScope(CEvent&) {}
    ~CStopScope() {}
  };
  void PostMsg(int, int, int, void*) {}
};
} // namespace KODI::MESSAGING

struct CSettings
{
  static constexpr auto SETTING_SERVICES_WEBSERVERSSL = "services.webserverssl";
  bool GetBool(const std::string&) const { return false; }
};
struct CAdvancedSettings
{
  bool m_jsonOutputCompact{true};
  std::vector<std::string> m_jsonAllowOrigins;
};
struct Announcers
{
  template<typename T> void AddAnnouncer(T*) {}
  template<typename T> void RemoveAnnouncer(T*) {}
};
struct CSettingsComponent
{
  std::shared_ptr<CAdvancedSettings> GetAdvancedSettings()
  {
    static auto advanced = std::make_shared<CAdvancedSettings>();
    return advanced;
  }
  std::shared_ptr<CSettings> GetSettings() { return std::make_shared<CSettings>(); }
};
struct CServiceBroker
{
  struct Logs
  {
    Logger GetLogger(const std::string&) const { return std::make_shared<LogOfOne>(); }
    bool CanLogComponent(int) const { return false; }
  };
  static Logs GetLogging() { return {}; }
  static CNetwork& GetNetwork()
  {
    static CNetwork network;
    return network;
  }
  static CSettingsComponent* GetSettingsComponent()
  {
    static CSettingsComponent settings;
    return &settings;
  }
  static Announcers* GetAnnouncementManager()
  {
    static Announcers announcers;
    return &announcers;
  }
  static std::shared_ptr<KODI::MESSAGING::CApplicationMessenger> GetAppMessenger() { return nullptr; }
};
