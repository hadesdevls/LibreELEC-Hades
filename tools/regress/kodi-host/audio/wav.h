// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once

#include "engine.h"

#include <cstdio>
#include <stdexcept>

inline std::string WriteTestWav(int channels, int samples, const std::string& name, int bits = 16)
{
  const std::string path = TestFile(name);
  FILE* f = fopen(path.c_str(), "wb");
  if (!f)
    throw std::runtime_error("Cannot create " + path);
  const auto u32 = [f](uint32_t v) { fwrite(&v, 4, 1, f); };
  const auto u16 = [f](uint16_t v) { fwrite(&v, 2, 1, f); };
  const uint32_t size = samples * channels * bits / 8;
  fwrite("RIFF", 4, 1, f);
  u32(36 + size);
  fwrite("WAVEfmt ", 8, 1, f);
  u32(16);
  u16(1);
  u16(channels);
  u32(48000);
  u32(48000 * channels * bits / 8);
  u16(channels * bits / 8);
  u16(bits);
  fwrite("data", 4, 1, f);
  u32(size);
  for (uint32_t i = 0; i < size / 2; ++i)
    u16(8000);
  const bool writeFailed = std::ferror(f);
  if (std::fclose(f) != 0 || writeFailed)
    throw std::runtime_error("Cannot write " + path);
  return path;
}
