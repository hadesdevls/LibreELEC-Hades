// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests of the music player: a URL, by its file name
#include <string>
class CURL
{
public:
  explicit CURL(const std::string& path = {}) : m_fileName(path)
  {
    // For the SMB fixtures Kodi's file name starts at the share, after the host.
    if (path.compare(0, 6, "smb://") == 0)
    {
      const auto slash = path.find('/', 6);
      m_fileName = slash == std::string::npos ? std::string{} : path.substr(slash + 1);
    }
  }
  const std::string& GetFileName() const { return m_fileName; }

private:
  std::string m_fileName;
};
