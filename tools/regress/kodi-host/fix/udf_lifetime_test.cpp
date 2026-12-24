/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Exercise the application and UDF lifetime together. Read the in-tree ISO with
 * libudfread. Only the backing file, the log and unrelated services are doubles.
 */
#include <algorithm>
#include <array>
#include <atomic>
#include <barrier>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <semaphore>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <udfread/blockinput.h>
#include <udfread/udfread.h>

using CCriticalSection = std::recursive_mutex;
using namespace std::chrono_literals;

namespace
{
const char* fixture;
std::atomic_bool logging{false};
std::atomic_int opens{0}, closes{0}, stats{0}, late{0}, reads{0}, mounts{0};
std::binary_semaphore entered(0), resume(0);
enum class Pause { NONE, OPEN, CLOSE, READ };
std::atomic<Pause> paused{Pause::NONE};
thread_local udfread_block_input* lastInput = nullptr;

void require(bool value, const char* detail)
{
  if (!value)
  {
    std::fprintf(stderr, "FAIL: %s\n", detail);
    std::exit(1);
  }
}

void pauseAt(Pause where)
{
  if (paused.compare_exchange_strong(where, Pause::NONE))
  {
    entered.release();
    require(resume.try_acquire_for(10s), "background operation stalled");
  }
}

void serviceUse()
{
  if (!logging)
    ++late;
}
} // namespace

extern "C" int __real_udfread_open_input(udfread*, udfread_block_input*);
extern "C" int __wrap_udfread_open_input(udfread* volume, udfread_block_input* input)
{
  ++mounts;
  lastInput = input;
  return __real_udfread_open_input(volume, input);
}

struct CURL
{
  explicit CURL(std::string path) : value(std::move(path)) {}
  bool IsProtocol(const char*) const { return value.starts_with("udf://"); }
  std::string GetHostName() const { return value.substr(6); }
  static std::string GetRedacted(const std::string& url) { return url; }
  std::string value;
};

namespace URIUtils
{
bool IsHD(const std::string& path) { return path == "local"; }
bool IsInternetStream(const std::string&) { return false; }
} // namespace URIUtils

namespace XFILE
{
struct CHttpSourceMemory
{
  static std::string ShortForLog(const std::string& path) { return path; }
};

class CFile
{
public:
  ~CFile() { require(!m_file, "unclosed image"); }
  bool Open(const std::string& path)
  {
    serviceUse();
    pauseAt(Pause::OPEN);
    if (path == "missing")
      return false;
    m_bad = path == "invalid";
    m_file = std::fopen(fixture, "rb");
    require(m_file != nullptr, "ISO fixture");
    ++opens;
    return true;
  }
  void Close()
  {
    serviceUse();
    pauseAt(Pause::CLOSE);
    require(m_file && std::fclose(m_file) == 0, "duplicate file close");
    m_file = nullptr;
    ++closes;
  }
  int64_t GetLength() const
  {
    require(std::fseek(m_file, 0, SEEK_END) == 0, "ISO length");
    return std::ftell(m_file);
  }
  int64_t Seek(int64_t n, int origin) { return std::fseek(m_file, n, origin) ? -1 : std::ftell(m_file); }
  ssize_t Read(void* dst, size_t size)
  {
    serviceUse();
    pauseAt(Pause::READ);
    ++reads;
    if (m_bad)
      return -1;
    return std::fread(dst, 1, size, m_file);
  }

private:
  std::FILE* m_file{nullptr};
  bool m_bad{false};
};
} // namespace XFILE

enum { LOGINFO, LOGERROR, LOGDEBUG };
class CLog
{
public:
  template<class... Args>
  static void Log(int, std::string_view fmt, Args&&...)
  {
    serviceUse();
    if (fmt.starts_with("CUDFBlockInput: of "))
      ++stats;
  }
  template<class... Args>
  static void LogF(int level, std::string_view fmt, Args&&... args)
  {
    Log(level, fmt, std::forward<Args>(args)...);
  }
  void UnregisterFromSettings() {}
  void Deinitialize() { logging = false; }
};

class CAppParams {};
struct CResourcesComponent {};
struct CSettingsComponent
{
  void Initialize() {}
  void Deinitialize() {}
};
struct CServiceBroker
{
  static void RegisterAppParams(const std::shared_ptr<CAppParams>&) {}
  static void UnregisterAppParams() {}
  static void CreateLogging() { logging = true; }
  static void DestroyLogging() { logging = false; }
  static CLog& GetLogging() { static CLog log; return log; }
  static void RegisterResourcesComponent(std::unique_ptr<CResourcesComponent>) {}
  static void UnregisterResourcesComponent() {}
  static void RegisterSettingsComponent(std::shared_ptr<CSettingsComponent>) {}
  static CSettingsComponent* GetSettingsComponent() { static CSettingsComponent s; return &s; }
  static void UnregisterSettingsComponent() {}
};

#include "filesystem/UDFBlockInput.cpp"
#include "filesystem/UDFContext.cpp"
#include "application/AppEnvironment.cpp"

namespace
{
void start()
{
  CAppEnvironment::SetUp(std::make_shared<CAppParams>());
}

void finish()
{
  require(!logging && late == 0, "file or log used after shutdown");
  require(opens == closes, "file left open");
}

auto openVolume(const std::string& name)
{
  auto volume = XFILE::CUDFContext::Get(name);
  require(volume && volume->GetHandle(), "open volume");
  return volume;
}

void reuse()
{
  start();
  {
    auto local = openVolume("local");
    require(openVolume("local") == local, "shared local volume");
  }
  require(opens == 1 && closes == 1 && stats == 0, "local close");
  int initialReads;
  {
    XFILE::CUDFMount menu("udf://remote");
    auto volume = openVolume("remote");
    UDFDIR* root = udfread_opendir(volume->GetHandle(), "/");
    udfread_dirent entry{};
    require(root && udfread_readdir(root, &entry), "read ISO directory");
    udfread_closedir(root);
    initialReads = reads;
  }
  require(mounts == 2 && opens == 2 && closes == 2 && stats == 0, "suspend");
  auto volume = openVolume("remote");
  require(mounts == 2 && opens == 2 && reads == initialReads, "reopen without a read");
  std::array<uint8_t, 64 * UDF_BLOCK_SIZE> block{};
  require(lastInput->read(lastInput, 0, block.data(), 1, 0) == 1, "cached read after suspend");
  require(opens == 2 && reads == initialReads, "cached read touched the server");
  require(lastInput->read(lastInput, 0, block.data(), 64, 0) == 64, "full read after suspend");
  require(opens == 3 && reads == initialReads + 1, "full read did not reopen once");
  volume.reset();
  require(opens == closes, "new handle still open");
  CAppEnvironment::TearDown();
  require(stats == 1, "idle volume was not closed with the application");
  finish();
  std::printf("idle: mounts=%d reads=%d opens=%d closes=%d stats=%d late=%d\n",
              mounts.load(), reads.load(), opens.load(), closes.load(), stats.load(), late.load());
}

void retained()
{
  start();
  const int initial = stats;
  auto volume = openVolume("retained");
  auto* input = lastInput;
  UDFDIR* directory = udfread_opendir(volume->GetHandle(), "/");
  require(directory != nullptr, "menu on retained volume");
  CAppEnvironment::TearDown();
  require(stats == initial + 1, "live input not retired");
  require(!XFILE::CUDFContext::Get("retained"), "mount admitted after shutdown");
  std::array<uint8_t, 64 * UDF_BLOCK_SIZE> block{};
  require(input->read(input, 0, block.data(), 1, 0) < 0, "cached read after shutdown");
  require(input->read(input, 0, block.data(), 64, 0) < 0, "full read after shutdown");
  udfread_closedir(directory);
  finish();
  start();
  auto other = openVolume("retained");
  require(volume != other, "old session reused");
  volume.reset();
  require(stats == initial + 1, "duplicate final statistics");
  other.reset();
  CAppEnvironment::TearDown();
  require(stats == initial + 2, "new session did not close");
  finish();
}

void expiration()
{
  start();
  const int initial = stats;
  const int count = mounts;
  openVolume("expired");
  {
    std::unique_lock lock(g_mountLock);
    g_idleSince -= 61s;
  }
  openVolume("expired");
  require(stats == initial + 1 && mounts == count + 2, "expired volume reused");
  CAppEnvironment::TearDown();
  require(stats == initial + 2, "replacement not closed");
  finish();
}

void failures()
{
  start();
  require(!XFILE::CUDFContext::Get("missing"), "missing image accepted");
  require(!XFILE::CUDFContext::Get("invalid"), "invalid volume accepted");
  openVolume("valid");
  CAppEnvironment::TearDown();
  finish();
}

void overlap(Pause where)
{
  start();
  auto anchor = openVolume("anchor");
  auto volume = where == Pause::OPEN ? nullptr : openVolume("overlap");
  auto* input = lastInput;
  paused = where;
  std::thread pending([&, held = std::move(volume)]() mutable {
    if (where == Pause::OPEN)
      require(!XFILE::CUDFContext::Get("in-flight"), "late mount published");
    if (where == Pause::READ)
    {
      std::array<uint8_t, 64 * UDF_BLOCK_SIZE> blocks{};
      require(input->read(input, 0, blocks.data(), 64, 0) == 64, "interrupted read");
    }
    held.reset();
  });
  require(entered.try_acquire_for(10s), "expected operation not reached");
  std::thread stop([] { CAppEnvironment::TearDown(); });
  const auto deadline = std::chrono::steady_clock::now() + 10s;
  while (XFILE::CUDFContext::Get("anchor"))
  {
    require(std::chrono::steady_clock::now() < deadline, "shutdown blocked by global lock");
    std::this_thread::yield();
  }
  require(logging, "shutdown overtook an active operation");
  resume.release();
  pending.join();
  stop.join();
  anchor.reset();
  finish();
}

void concurrent()
{
  start();
  constexpr int n = 8;
  std::barrier ready(n);
  std::array<std::thread, n> threads;
  std::array<std::shared_ptr<XFILE::CUDFContext>, n> volumes;
  for (int i = 0; i < n; ++i)
    threads[i] = std::thread([&, i] {
      ready.arrive_and_wait();
      volumes[i] = openVolume("shared");
    });
  for (auto& t : threads)
    t.join();
  for (const auto& volume : volumes)
    require(volume == volumes.front(), "concurrent mounts did not converge");
  volumes.fill(nullptr);
  const int before = stats;
  for (int i = 0; i < n; ++i)
    volumes[i] = openVolume("distinct-" + std::to_string(i));
  for (int i = 0; i < n; ++i)
    threads[i] = std::thread([&, i] {
      ready.arrive_and_wait();
      volumes[i].reset();
    });
  for (auto& t : threads)
    t.join();
  CAppEnvironment::TearDown();
  require(stats == before + n + 1, "lost or duplicate statistics during eviction");
  finish();
}
} // namespace

int main(int argc, char** argv)
{
  require(argc == 2, "one ISO fixture required");
  fixture = argv[1];
  reuse();
  retained();
  expiration();
  failures();
  overlap(Pause::OPEN);
  overlap(Pause::CLOSE);
  overlap(Pause::READ);
  concurrent();
  std::puts("UDF LIFETIME PASSED");
}
