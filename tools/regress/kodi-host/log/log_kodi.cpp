/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Kodi's own log (utils/log.cpp) with the thread that writes its file (audio/music/document_build.py, "logkodi"), on
// a disk that takes its time or stops: write() of this program is the disk.

#include "CompileInfo.h"
#include "FileItemList.h"
#include "ServiceBroker.h"
#include "application/AppParams.h"
#include "filesystem/File.h"
#include "filesystem/IFile.h"
#include "platform/linux/LogQueue.h"
#include "resources/ResourcesComponent.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "settings/lib/SettingsManager.h"
#include "utils/BitstreamStats.h"
#include "utils/CharsetConverter.h"
#include "utils/URIUtils.h"
#include "utils/log.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <regex>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <gtest/gtest.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace std::chrono_literals;

// ---- What surrounds the log: files of the disk, and settings that nobody asks for

extern "C" void LeftOut()
{
}
CServiceBroker::CServiceBroker() = default;
CServiceBroker::~CServiceBroker() = default;
CCharsetConverter::CCharsetConverter() = default;
const char* CCompileInfo::GetAppName()
{
  return "Kodi";
}
CLog& CServiceBroker::GetLogging()
{
  static auto& log = *new CLog;
  return log;
}
CAppParams::CAppParams() = default;
CAppParams::~CAppParams() = default;
std::shared_ptr<CAppParams> CServiceBroker::GetAppParams()
{
  return std::make_shared<CAppParams>();
}
std::shared_ptr<CSettingsComponent> CServiceBroker::GetSettingsComponent()
{
  alignas(CSettingsComponent) static std::byte unused[sizeof(CSettingsComponent)];
  return {std::shared_ptr<void>{}, reinterpret_cast<CSettingsComponent*>(unused)};
}
std::shared_ptr<CSettings> CSettingsComponent::GetSettings() const
{
  alignas(CSettings) static std::byte unused[sizeof(CSettings)];
  return {std::shared_ptr<void>{}, reinterpret_cast<CSettings*>(unused)};
}
void CSettingsManager::RegisterSettingOptionsFiller(const std::string&,
                                                    const IntegerSettingOptionsFiller&)
{
}
void CSettingsManager::RegisterSettingsHandler(ISettingsHandler*, bool)
{
}
void CSettingsManager::RegisterCallback(ISettingCallback*, const SettingsContainer&)
{
}
std::string URIUtils::AddFileToFolder(const std::string& folder, const std::string& file)
{
  return folder + '/' + file;
}
XFILE::CFile::CFile() = default;
XFILE::CFile::~CFile() = default;
XFILE::CFileStreamBuffer::~CFileStreamBuffer() = default;
namespace
{
std::string opened;
}
bool XFILE::CFile::OpenForWrite(const std::string& name, bool)
{
  opened = name;
  return true;
}
ssize_t XFILE::CFile::Write(const void* data, size_t size)
{
  std::ofstream(opened, std::ios::binary).write(static_cast<const char*>(data), size);
  return size;
}
bool XFILE::CFile::Delete(const std::string& name)
{
  return std::filesystem::remove(name);
}
bool XFILE::CFile::Rename(const std::string& from, const std::string& to)
{
  std::error_code error;
  std::filesystem::rename(from, to, error);
  return !error;
}

// ---- The disk

namespace
{
std::atomic<int> diskMs{0}; //!< that a write to the log takes; -1: it does not come back
}
extern "C" ssize_t write(int file, const void* data, size_t size)
{
  if (file > 2 && diskMs != 0)
  {
    while (diskMs < 0)
      std::this_thread::sleep_for(10ms);
    std::this_thread::sleep_for(std::chrono::milliseconds(diskMs));
  }
  return syscall(SYS_write, file, data, size);
}

namespace
{
using Clock = std::chrono::steady_clock;
constexpr int LINES = 300;

struct LogOfKodi : testing::Test
{
  void SetUp() override
  {
    auto pattern = (std::filesystem::temp_directory_path() / "log-XXXXXX").string();
    ASSERT_NE(nullptr, mkdtemp(pattern.data()));
    folder = pattern;
  }
  void TearDown() override { std::filesystem::remove_all(folder); }

  std::vector<std::string> Lines(const char* name) const
  {
    std::ifstream input(folder / name, std::ios::binary);
    std::string bom(3, ' ');
    input.read(bom.data(), 3);
    EXPECT_EQ("\xEF\xBB\xBF", bom);
    std::vector<std::string> lines;
    for (std::string line; std::getline(input, line);)
      lines.push_back(line);
    return lines;
  }
  //! Each Kodi is a process of its own
  int Kodi(const std::function<void(CLog&)>& what) const
  {
    std::fflush(nullptr);
    const pid_t child = fork();
    if (child == 0)
    {
      const rlimit none{0, 0};
      setrlimit(RLIMIT_CORE, &none);
      CLog& log = CServiceBroker::GetLogging();
      log.Initialize(folder);
      what(log);
      std::_Exit(testing::Test::HasFailure() ? 1 : 0);
    }
    int status = -1;
    EXPECT_EQ(child, waitpid(child, &status, 0));
    return status;
  }
  bool HasMemory() const
  {
    return std::filesystem::exists(CLogQueue::MemoryFile(folder / "kodi.log"));
  }
  //! The numbers of the lines "said N" of a log
  static std::vector<int> Said(const std::vector<std::string>& lines)
  {
    std::vector<int> said;
    for (const auto& line : lines)
      if (const auto at = line.find(": said "); at != std::string::npos)
        said.push_back(std::stoi(line.substr(at + 7)));
    return said;
  }
  static std::vector<int> UpTo(int count)
  {
    std::vector<int> all(count);
    for (int i = 0; i < count; ++i)
      all[i] = i;
    return all;
  }
  std::filesystem::path folder;
};

TEST_F(LogOfKodi, TheLinesAreThoseOfKodi)
{
  EXPECT_EQ(0, Kodi(
                   [this](CLog& log)
                   {
                     EXPECT_TRUE(HasMemory());
                     CLog::Log(LOGINFO, "one\nand below");
                     CLog::Log(LOGERROR, "two");
                     CLog::Log("addon", LOGWARNING, "three");
                     for (int i = 0; i < 5; ++i)
                       CLog::Log(LOGINFO, "again");
                     CLog::Log(LOGDEBUG, "four");
                     log.Deinitialize();
                   }));
  EXPECT_FALSE(HasMemory());
  const auto lines = Lines("kodi.log");
  const std::string time = R"(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d\.\d{3} T:\d+ {0,5} +)";
  const std::vector<std::string> wanted{
      time + "info <general>: one", " {51}and below",
      time + "error <general>: two", time + "warning <addon>: three",
      time + "info <general>: again", time + "info <general>: Skipped 4 duplicate messages\\.\\.",
      time + "debug <general>: four"};
  ASSERT_EQ(wanted.size(), lines.size());
  for (size_t i = 0; i < wanted.size(); ++i)
    EXPECT_TRUE(std::regex_match(lines[i], std::regex(wanted[i]))) << lines[i];
}

// The one of the sound says something each 5 ms, and each write takes 0.7 s, as in issue #75.
TEST_F(LogOfKodi, TheSoundDoesNotWaitForTheDisk)
{
  EXPECT_EQ(0, Kodi(
                   [](CLog& log)
                   {
                     diskMs = 700;
                     double worst = 0;
                     for (int i = 0; i < LINES; ++i)
                     {
                       const auto start = Clock::now();
                       CLog::Log(LOGINFO, "said {}", i);
                       const std::chrono::duration<double, std::milli> took = Clock::now() - start;
                       worst = std::max(worst, took.count());
                       std::this_thread::sleep_for(5ms);
                     }
                     EXPECT_LT(worst, 400);
                     log.Deinitialize();
                   }));
  EXPECT_EQ(UpTo(LINES), Said(Lines("kodi.log")));
}

// Kodi crashes, stops itself or is killed while the disk has stopped. The next one finds what it said.
TEST_F(LogOfKodi, TheNextKodiFinishesTheLog)
{
  for (const int signal : {SIGSEGV, SIGABRT, SIGKILL})
  {
    const int status = Kodi(
        [signal](CLog&)
        {
          diskMs = -1;
          for (int i = 0; i < LINES; ++i)
            CLog::Log(LOGINFO, "said {}", i);
          kill(getpid(), signal);
          for (;;)
            pause();
        });
    EXPECT_TRUE(WIFSIGNALED(status) && WTERMSIG(status) == signal);
    EXPECT_TRUE(Said(Lines("kodi.log")).empty());
    EXPECT_EQ(0, Kodi(
                     [](CLog& log)
                     {
                       CLog::Log(LOGINFO, "the next one");
                       log.Deinitialize();
                     }));
    EXPECT_EQ(UpTo(LINES), Said(Lines("kodi.old.log")));
    EXPECT_EQ(1u, Lines("kodi.log").size());
  }
  EXPECT_FALSE(HasMemory());
}

// Two Kodis with the same folder, or no memory to share: the log is written as before.
TEST_F(LogOfKodi, WithoutTheMemoryItIsWrittenAsBefore)
{
  const auto memory = CLogQueue::MemoryFile(folder / "kodi.log");
  std::filesystem::create_directory(memory);
  EXPECT_EQ(0, Kodi(
                   [](CLog& log)
                   {
                     for (int i = 0; i < LINES; ++i)
                       CLog::Log(LOGINFO, "said {}", i);
                     log.Deinitialize();
                   }));
  EXPECT_EQ(UpTo(LINES), Said(Lines("kodi.log")));
  std::filesystem::remove(memory);
}
} // unnamed namespace

int main(int argc, char** argv)
{
  testing::InitGoogleTest(&argc, argv);
  const int result = RUN_ALL_TESTS();
  std::fflush(nullptr);
  _exit(result);
}
