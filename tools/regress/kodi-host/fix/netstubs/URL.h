// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// CURL for the host test of CFileCache with real threads (netcache_test.cpp): what FileCache.cpp, File.h and IFile
// name of it
#pragma once

#include <string>

class CURL
{
public:
  CURL() = default;
  explicit CURL(const std::string& url) : m_url(url) {}
  const std::string& Get() const { return m_url; }
  std::string GetRedacted() const { return m_url; }
  bool IsProtocol(const std::string& type) const { return m_url.starts_with(type + "://"); }
  std::string m_url;
};
