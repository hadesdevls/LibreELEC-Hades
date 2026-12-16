// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests of the music player: the item of a file, with what PAPlayer reads of it (no offsets, no tag, no
// properties)
#include "URL.h"
#include "music/tags/MusicInfoTag.h"

#include <cstdint>
#include <map>
#include <string>
// a property's value (CVariant), as a number
class CFileItemValue
{
public:
  CFileItemValue(double v = 0) : m_v(v) {}
  int64_t asInteger() const { return static_cast<int64_t>(m_v); }
  double asDouble() const { return m_v; }

private:
  double m_v;
};
class CFileItem
{
public:
  CFileItem() = default;
  explicit CFileItem(const std::string& path) : m_path(path) {}
  const std::string& GetPath() const { return m_path; }
  const std::string& GetDynPath() const { return m_path; }
  CURL GetDynURL() const { return CURL(m_path); }
  int64_t GetStartOffset() const { return 0; }
  int64_t GetEndOffset() const { return 0; }
  bool HasMusicInfoTag() const { return false; }
  MUSIC_INFO::CMusicInfoTag* GetMusicInfoTag() { return &m_tag; }
  const MUSIC_INFO::CMusicInfoTag* GetMusicInfoTag() const { return &m_tag; }
  bool HasProperty(const std::string& key) const { return m_properties.count(key) != 0; }
  CFileItemValue GetProperty(const std::string& key) const
  {
    const auto it = m_properties.find(key);
    return it == m_properties.end() ? CFileItemValue() : it->second;
  }

private:
  std::string m_path;
  MUSIC_INFO::CMusicInfoTag m_tag;
  std::map<std::string, CFileItemValue> m_properties;
};
