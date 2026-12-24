// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The lines of System information as a name and its value (windows/SystemInfoLine.h).

#include "windows/SystemInfoLine.h"

#include <iostream>

using namespace KODI::SYSTEMINFO;

namespace
{
int failures = 0;
int checks = 0;

void Check(bool good, const std::string& what)
{
  ++checks;
  failures += !good;
  std::cout << (good ? "ok: " : "FAIL: ") << what << '\n';
}

void Cut(const std::string& text, const Line& wanted)
{
  const Line line = Split(text);
  Check(line == wanted, "\"" + text + "\": \"" + line.name + "\", \"" + line.value + "\"");
}
} // namespace

int main()
{
  Cut("CPU: AMD Ryzen 9 7950X3D", {"CPU", "AMD Ryzen 9 7950X3D"});
  Cut("System uptime: 1 day, 2:14", {"System uptime", "1 day, 2:14"});
  Cut("MAC address: 52:54:00:12:34:56", {"MAC address", "52:54:00:12:34:56"});
  Cut("Fans: CPU 900 rpm, case: 700 rpm", {"Fans", "CPU 900 rpm, case: 700 rpm"});
  Cut("画面解像度：3840x2160", {"画面解像度", "3840x2160"});
  Cut("Screen resolution:", {"Screen resolution", ""});
  Cut("Screen resolution: ", {"Screen resolution", ""});
  Cut("virgl (LLVMPIPE)", {"", "virgl (LLVMPIPE)"});
  Cut(": alone", {"", ": alone"});
  Cut("12:30", {"", "12:30"});
  Cut("", {"", ""});
  Cut("  GPU :  NVIDIA  ", {"GPU", "NVIDIA"});

  const auto disk = Disk("/dev/sda2       455G  43G  412G  10% /storage");
  Check(disk && *disk == Line{"/storage", "43 GB / 455 GB, 10%"}, "a disk: its folder, and what is used of it");
  const auto spaced = Disk("//nas/my films   1.8T  920G  880G  52% /storage/my films");
  Check(spaced && *spaced == Line{"/storage/my films", "920 GB / 1.8 TB, 52%"}, "names with spaces");
  const auto empty = Disk("tmpfs  0  0  0  0% /var/media");
  Check(empty && *empty == Line{"/var/media", "0 / 0, 0%"}, "sizes without a unit");
  Check(!Disk("Filesystem      Size  Used Avail Use% Mounted on"), "the headings are no disk");
  Check(!Disk("") && !Disk("/dev/sda2 10%"), "nor is half a line");
  if (failures)
    std::cout << "NOT ALL PASSED: " << failures << " of " << checks << " failed\n";
  else
    std::cout << "ALL PASSED: " << checks << " of " << checks << '\n';
  return failures ? 1 : 0;
}
