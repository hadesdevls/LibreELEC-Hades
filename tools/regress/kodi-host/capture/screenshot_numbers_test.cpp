// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades

#include "utils/ScreenshotNumbers.h"

#include <cstdio>

int main()
{
  using KODI::RENDERING::CAPTURE::CScreenshotNumbers;
  int checks = 0;
  int failed = 0;
  const auto check = [&](bool ok, const char* what) {
    ++checks;
    if (!ok)
    {
      ++failed;
      std::printf("FAIL: %s\n", what);
    }
  };

  for (const char* file : {"screenshot00000.png", "screenshot00000-sdr.png",
                           "screenshot00000-video.png", "screenshot00000-video-sdr.png",
                           "ScreenShot00000-SDR.PNG"})
  {
    CScreenshotNumbers numbers(false);
    numbers.Include(file);
    check(numbers.Next() == 1, file);
  }
  CScreenshotNumbers frame(true);
  frame.Include("screenshot00000.png");
  check(frame.Next() == 0, "video numbering is independent");
  frame.Include("video00000-sdr.png");
  check(frame.Next() == 1, "keep the SDR copy of a video frame");
  frame.Include("video00001.png");
  check(frame.Next() == 2, "keep the original video frame");

  CScreenshotNumbers screen(false);
  for (const char* unrelated : {"", "screenshot", "screenshot0000.png", "screenshot000000.png",
                                "screenshot00000.png.bak", "screenshot00000-cover.png",
                                "screenshot-0000.png", "screenshot+0000.png", "screenshot0000x.png",
                                "screenshot65536.png", "screenshot99999-video.png", "video00000.png"})
  {
    screen.Include(unrelated);
    check(screen.Next() == 0, unrelated);
  }
  screen.Include("screenshot00002.png");
  screen.Include("screenshot00000-video-sdr.png");
  screen.Include("screenshot00000-video-sdr.png");
  check(screen.Next() == 1, "first gap, duplicate entries");
  screen.Include("screenshot00001-sdr.png");
  check(screen.Next() == 3, "fill that gap");

  char name[48];
  for (unsigned int n = 3; n < 65535; ++n)
  {
    std::snprintf(name, sizeof(name), "screenshot%05u-sdr.png", n);
    screen.Include(name);
  }
  check(screen.Next() == 65535, "last number available");
  screen.Include("screenshot65535.png");
  check(!screen.Next(), "no free number");

  std::printf("Screenshot numbers: %d checks, %d failed\n", checks, failed);
  return failed != 0 || checks != 24;
}
