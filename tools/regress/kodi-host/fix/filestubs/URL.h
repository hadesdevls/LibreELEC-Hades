// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// CURL for the host test of CFile::Open (fileopen_test.cpp): what File.cpp, FileCache.cpp, IFile.cpp and
// UDFBlockInput.cpp name of it. The whole address is kept as it is given; the protocol is what comes before "://"
#pragma once

#include <string>

class CURL
{
public:
  CURL() = default;
  explicit CURL(std::string url) : m_url(std::move(url)) {}

  void Parse(std::string url) { m_url = std::move(url); }
  const std::string& Get() const { return m_url; }
  std::string GetRedacted() const { return m_url; }
  static std::string GetRedacted(std::string path) { return path; }
  std::string GetProtocol() const
  {
    const auto at = m_url.find("://");
    return at == std::string::npos ? std::string() : m_url.substr(0, at);
  }
  bool IsProtocol(const char* protocol) const { return GetProtocol() == protocol; }
  std::string GetFileName() const { return m_url; }
  std::string GetShareName() const { return std::string(); }
  void SetOptions(std::string) {}
  void SetOption(const std::string&, const std::string&) {}
  void SetProtocolOption(const std::string&, const std::string&) {}
  void SetUserName(const std::string&) {}
  void SetPassword(const std::string&) {}

  std::string m_url;
};
