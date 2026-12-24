/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include "../URL.h"
#include "../host_stubs.h"

namespace XFILE
{
class CFile
{
public:
  static bool Exists(const std::string& path, bool = true)
  {
    return std::filesystem::is_regular_file(path);
  }
  static bool Exists(const CURL& url, bool = true) { return Exists(url.Get()); }
  ssize_t LoadFile(const CURL& url, std::vector<uint8_t>& buffer)
  {
    return LoadFile(url.Get(), buffer);
  }
  ssize_t LoadFile(const std::string& path, std::vector<uint8_t>& buffer)
  {
    std::ifstream in(path, std::ios::binary);
    if (!in)
      return -1;
    buffer.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return static_cast<ssize_t>(buffer.size());
  }
};
} // namespace XFILE
