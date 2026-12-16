// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// CURL for the host test of the file cache: what CSimpleFileCache and IFile name
#pragma once

#include <string>

class CURL
{
public:
  CURL() = default;
  explicit CURL(const std::string& url) : m_url(url) {}
  std::string m_url;
};
