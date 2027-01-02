// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
#pragma once
#include <string>
class CSetting
{
public:
  explicit CSetting(std::string id) : m_id(std::move(id)) {}
  virtual ~CSetting() = default;
  const std::string& GetId() const { return m_id; }

private:
  std::string m_id;
};
class CSettingBool : public CSetting
{
public:
  CSettingBool(std::string id, bool value) : CSetting(std::move(id)), m_value(value) {}
  bool GetValue() const { return m_value; }

private:
  bool m_value;
};
