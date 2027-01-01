/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  What lang/tags_test.cpp needs of Kodi's URIUtils, for paths of plain folders
 */
#pragma once

#include <string>

struct URIUtils
{
  static std::string GetFileName(const std::string& path) { return path.substr(path.rfind('/') + 1); }
  static std::string GetExtension(const std::string& path)
  {
    const std::string name = GetFileName(path);
    const auto dot = name.rfind('.');
    return dot == std::string::npos ? std::string() : name.substr(dot);
  }
  static void RemoveExtension(std::string& path) { path.resize(path.size() - GetExtension(path).size()); }
  static bool IsInArchive(const std::string&) { return false; }
};
