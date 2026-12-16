// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests of the music player: a URL, by its file name
#include <string>
class CURL
{
public:
  explicit CURL(const std::string& fileName = {}) : m_fileName(fileName) {}
  const std::string& GetFileName() const { return m_fileName; }

private:
  std::string m_fileName;
};
