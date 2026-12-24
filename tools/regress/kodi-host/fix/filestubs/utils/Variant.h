// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// CVariant for the host test of CFile::Open (fileopen_test.cpp): named by IDirectory.h, which File.cpp reads through
// Directory.h and DirectoryCache.h; no value is kept
#pragma once

#include <string>

class CVariant
{
public:
  CVariant() = default;
  CVariant(int) {}
  CVariant(const char*) {}
  // (IDirectory::CanRetryListing() reads them; no test calls it)
  const CVariant& operator[](const char*) const { return *this; }
  std::string asString() const { return {}; }
  bool asBoolean() const { return false; }
};
