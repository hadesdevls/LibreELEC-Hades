// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests: a local file
#include <cstdint>
#include <cstdio>
#include <string>
namespace XFILE
{
constexpr unsigned int READ_TRUNCATED = 0x01;
enum class IOControl
{
  SEEK_POSSIBLE = 2
};
class CFile
{
public:
  ~CFile()
  {
    if (f)
      fclose(f);
  }
  bool Open(const std::string& name, unsigned int = 0)
  {
    f = fopen(name.c_str(), "rb");
    noLength = name.find("nolength") != std::string::npos;
    return f != nullptr;
  }
  int IoControl(IOControl, void*) { return 1; }
  int64_t GetLength()
  {
    if (noLength)
      return 0; // (as a stream of which no length is known)
    const long at = ftell(f);
    fseek(f, 0, SEEK_END);
    const long end = ftell(f);
    fseek(f, at, SEEK_SET);
    return end;
  }
  int GetChunkSize() { return 0; }
  ssize_t Read(void* b, size_t n) { return fread(b, 1, n, f); }
  int64_t Seek(int64_t pos, int whence = SEEK_SET)
  {
    fseek(f, pos, whence);
    return ftell(f);
  }

private:
  FILE* f = nullptr;
  bool noLength = false;
};
} // namespace XFILE
