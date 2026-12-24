/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// What surrounds Kodi's own items, tags and cue sheets in TestCueDocument: the lists of extensions, the settings as
// they come, no log, and a temporary file that is one of the C library (document_build.py).

#include "ServiceManager.h"
#include "filesystem/File.h"
#include "settings/AdvancedSettings.h"
#include "settings/Settings.h"
#include "settings/SettingsComponent.h"
#include "test/TestUtils.h"
#include "utils/FileExtensionProvider.h"
#include "utils/log.h"

#include <cstddef>
#include <cstdio>
#include <memory>
#include <string>

#include <gtest/gtest.h>
#include <unistd.h>

//! the constructors of the application and of its language, which nothing here looks at
extern "C" void LeftOut()
{
}

int main(int argc, char** argv)
{
  testing::InitGoogleTest(&argc, argv);
  const int result = RUN_ALL_TESTS();
  std::fflush(nullptr);
  _exit(result); // (nor their destructors)
}

CFileExtensionProvider& CServiceManager::GetFileExtensionProvider()
{
  static auto& provider = *new CFileExtensionProvider;
  return provider;
}
std::string CFileExtensionProvider::GetMusicExtensions() const
{
  return ".flac|.mp3";
}
std::string CFileExtensionProvider::GetVideoExtensions() const
{
  return ".mkv";
}
std::string CFileExtensionProvider::GetPictureExtensions() const
{
  return ".jpg";
}
std::string CFileExtensionProvider::GetArchiveExtensions() const
{
  return ".zip";
}
std::string CFileExtensionProvider::GetCompoundArchiveExtensions() const
{
  return {};
}
std::string CFileExtensionProvider::GetFileFolderExtensions() const
{
  return ".zip";
}
bool CFileExtensionProvider::EncodedHostName(const std::string&) const
{
  return false;
}

std::shared_ptr<CAdvancedSettings> CSettingsComponent::GetAdvancedSettings() const
{
  static const auto settings = std::make_shared<CAdvancedSettings>();
  return settings;
}
std::shared_ptr<CSettings> CSettingsComponent::GetSettings() const
{
  alignas(CSettings) static std::byte unused[sizeof(CSettings)];
  return {std::shared_ptr<void>{}, reinterpret_cast<CSettings*>(unused)};
}
bool CSettings::GetBool(const std::string&) const
{
  return false;
}

CLog& CLog::GetInstance()
{
  alignas(CLog) static std::byte unused[sizeof(CLog)];
  return reinterpret_cast<CLog&>(unused);
}
bool CLog::CanLogComponent(uint32_t) const
{
  return false;
}
spdlog::level::level_enum CLog::MapLogLevel(int)
{
  return spdlog::level::off;
}
void CLog::FormatAndLogInternal(spdlog::level::level_enum,
                                uint32_t,
                                fmt::string_view,
                                fmt::format_args)
{
}

namespace
{
std::FILE* Handle(XFILE::CFile* file)
{
  return reinterpret_cast<std::FILE*>(file);
}
} // namespace
ssize_t XFILE::CFile::Read(void* data, size_t size)
{
  return std::fread(data, 1, size, Handle(this));
}
ssize_t XFILE::CFile::Write(const void* data, size_t size)
{
  return std::fwrite(data, 1, size, Handle(this));
}
int64_t XFILE::CFile::Seek(int64_t position, int whence)
{
  return std::fseek(Handle(this), position, whence) ? -1 : std::ftell(Handle(this));
}
CXBMCTestUtils::CXBMCTestUtils() = default;
CXBMCTestUtils& CXBMCTestUtils::Instance()
{
  static CXBMCTestUtils utils;
  return utils;
}
XFILE::CFile* CXBMCTestUtils::CreateTempFile(const std::string&)
{
  return reinterpret_cast<XFILE::CFile*>(std::tmpfile());
}
bool CXBMCTestUtils::DeleteTempFile(XFILE::CFile* file)
{
  return !std::fclose(Handle(file));
}
