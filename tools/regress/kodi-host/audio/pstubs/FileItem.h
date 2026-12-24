// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// Music player host tests. A song can carry its own start offset within a file.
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
  void SetDynPath(const std::string& path) { m_dynPath = path; }
  const std::string& GetDynPath() const { return m_dynPath.empty() ? m_path : m_dynPath; }
  CURL GetDynURL() const { return CURL(GetDynPath()); }
  int64_t GetStartOffset() const { return m_start; }
  void SetStartOffset(int64_t value) { m_start = value; }
  int64_t GetEndOffset() const { return m_end; }
  void SetEndOffset(int64_t value) { m_end = value; }
  void SetProperty(const std::string& key, double value) { m_properties[key] = value; }
  bool HasMusicInfoTag() const { return !m_tag.GetAlbum().empty(); }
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
  std::string m_dynPath;
  int64_t m_start{0};
  int64_t m_end{0};
  MUSIC_INFO::CMusicInfoTag m_tag;
  std::map<std::string, CFileItemValue> m_properties;
};
