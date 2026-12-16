/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include "../host_stubs.h"

namespace ADDON
{
constexpr uint32_t SKIN_STRING_RANGE_START = 31000;
constexpr uint32_t SKIN_STRING_RANGE_END = 31999;
constexpr bool IsSkinStringId(uint32_t id) noexcept
{
  return id >= SKIN_STRING_RANGE_START && id <= SKIN_STRING_RANGE_END;
}

//! the skin in use: only its id
class CSkinInfo
{
public:
  explicit CSkinInfo(std::string id) : m_id(std::move(id)) {}
  const std::string& ID() const { return m_id; }

private:
  std::string m_id;
};
} // namespace ADDON
