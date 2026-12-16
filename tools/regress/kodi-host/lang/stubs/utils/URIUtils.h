/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include "../host_stubs.h"

class URIUtils
{
public:
  static std::string AddFileToFolder(const std::string& folder, const std::string& file)
  {
    std::string path = folder;
    if (!path.empty() && path.back() != '/')
      path += '/';
    return path + (file.starts_with('/') ? file.substr(1) : file);
  }
  template<typename... T>
  static std::string AddFileToFolder(const std::string& folder,
                                     const std::string& file,
                                     const T&... args)
  {
    return AddFileToFolder(AddFileToFolder(folder, file), args...);
  }
};
