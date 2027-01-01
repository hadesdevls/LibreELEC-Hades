/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <string>
#include <string_view>

//! a date of the registry of subtags, which the test does not look at
class CDateTime
{
public:
  bool SetFromRFC3339FullDate(std::string_view date)
  {
    m_date = date;
    return date.size() == 10;
  }
  bool SetFromDBDate(const std::string& date) { return SetFromRFC3339FullDate(date); }
  std::string GetAsLocalizedDate(bool = false) const { return m_date; }
  bool operator==(const CDateTime&) const = default;

private:
  std::string m_date;
};
