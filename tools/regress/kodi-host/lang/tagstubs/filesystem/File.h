/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace XFILE
{
struct CFile
{
  ssize_t LoadFile(const std::string& path, std::vector<uint8_t>& to)
  {
    std::ifstream from(path, std::ios::binary);
    to.assign(std::istreambuf_iterator<char>(from), {});
    return to.empty() ? -1 : static_cast<ssize_t>(to.size());
  }
};
} // namespace XFILE
