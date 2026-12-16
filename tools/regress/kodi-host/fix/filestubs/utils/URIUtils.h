// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// URIUtils for the host test of CFile::Open (fileopen_test.cpp): an address is used as it is given, and what it is
// told by its protocol (a path that starts with '/' is on a local disk; http and https are streams of the internet)
#pragma once

#include "URL.h"

#include <string>

class URIUtils
{
public:
  static CURL SubstitutePath(const CURL& url, bool = false) { return url; }
  static CURL AddCredentials(CURL url) { return url; }
  static bool IsHD(const std::string& path) { return !path.empty() && path[0] == '/'; }
  static bool IsDVD(const std::string&) { return false; }
  static bool IsBlurayPath(const std::string&) { return false; }
  static bool IsInAPK(const std::string&) { return false; }
  static bool IsInternetStream(const std::string& path, bool = false)
  {
    const std::string protocol = CURL(path).GetProtocol();
    return protocol == "http" || protocol == "https";
  }
  static bool IsNetworkFilesystem(const std::string& path) { return IsInternetStream(path); }
  static std::string GetDirectory(const std::string& path)
  {
    const auto at = path.rfind('/');
    return at == std::string::npos ? std::string() : path.substr(0, at + 1);
  }
  static void RemoveSlashAtEnd(std::string& path)
  {
    if (!path.empty() && path.back() == '/')
      path.pop_back();
  }
};
