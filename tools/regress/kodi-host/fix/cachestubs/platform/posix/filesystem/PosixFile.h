// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// CPosixFile for the host test of the file cache: the file of CSimpleFileCache (the cache on disk, not run there)
#pragma once

#include "filesystem/IFile.h"

namespace XFILE
{
class CPosixFile : public IFile
{
public:
  bool Open(const CURL&) override { return false; }
  bool Exists(const CURL&) override { return false; }
  int Stat(const CURL&, struct __stat64*) override { return -1; }
  ssize_t Read(void*, size_t) override { return -1; }
  int64_t Seek(int64_t, int) override { return -1; }
  void Close() override {}
  int64_t GetPosition() override { return -1; }
  int64_t GetLength() override { return -1; }
};
} // namespace XFILE
