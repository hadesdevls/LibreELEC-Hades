/*
 *  Copyright (C) 2026 Hades
 *  This file is part of LibreELEC Hades. It is not in Kodi as Team Kodi publishes it.
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Host test of the fans and temperatures of System information (HwmonSensors.h): a folder stands for /sys, with the
// hwmon devices of a desktop PC as their drivers write them (k10temp, amdgpu, two NVMe drives, two DDR4 modules, a
// Nuvoton Super-I/O chip with inputs that go nowhere, the firmware's fixed "acpitz"), and what each reading gives.

#include "platform/linux/HwmonSensors.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include <unistd.h>

using namespace KODI::PLATFORM::LINUX::HWMON;
namespace fs = std::filesystem;

static int g_failed = 0;
static int g_checks = 0;

static std::string Celsius(double c)
{
  return std::to_string(static_cast<int>(c + 0.5)) + " C";
}

static void Check(const std::string& what, const std::vector<Reading>& readings, const std::vector<std::string>& want)
{
  ++g_checks;
  const auto got = Lines(readings, "Fan speed", 85, Celsius);
  std::string text;
  for (const auto& line : got)
    text += "[" + line + "] ";
  std::cout << (got == want ? "ok   " : "FAIL ") << what << ": " << text << "\n";
  g_failed += got != want;
}

int main()
{
  const fs::path sys = fs::temp_directory_path() / ("hwmon-test-" + std::to_string(getpid()));
  const auto put = [&sys](const std::string& path, const std::string& text)
  {
    fs::create_directories((sys / path).parent_path());
    std::ofstream(sys / path) << text << "\n";
  };
  const std::string H = "class/hwmon/hwmon";

  Check("1 no hwmon at all", CSensors(sys.string()).Read(), {});

  // the processor and what the firmware calls a thermal zone: not here
  put(H + "0/name", "acpitz");
  put(H + "0/temp1_input", "16800");
  put(H + "1/name", "k10temp");
  put(H + "1/temp1_input", "45000");
  put(H + "1/temp1_label", "Tctl");
  // hwmon10 after hwmon2, though its name sorts before
  put(H + "10/name", "nvme");
  put(H + "10/temp1_input", "38850");
  put(H + "10/temp1_label", "Composite");
  put(H + "10/temp2_input", "61850");
  put(H + "10/temp2_label", "Sensor 1");
  put(H + "10/device/model", "WD_BLACK SN850X 2000GB                  ");
  put(H + "2/name", "nvme");
  put(H + "2/temp1_input", "41850");
  put(H + "2/device/model", "Samsung SSD 990 PRO 2TB                 ");
  put(H + "3/name", "jc42");
  put(H + "3/temp1_input", "35750");
  put(H + "4/name", "jc42");
  put(H + "4/temp1_input", "36250");
  put(H + "5/name", "amdgpu");
  put(H + "5/temp1_input", "50000");
  put(H + "5/temp1_label", "edge");
  put(H + "5/fan1_input", "0");
  put(H + "6/name", "nct6799");
  for (const auto& [channel, label, value] :
       std::vector<std::tuple<int, std::string, std::string>>{{1, "SYSTIN", "33000"},
                                                              {2, "CPUTIN", "44000"},
                                                              {3, "AUXTIN0", "127000"},
                                                              {7, "PECI Agent 0", "45000"}})
  {
    put(H + "6/temp" + std::to_string(channel) + "_input", value);
    put(H + "6/temp" + std::to_string(channel) + "_label", label);
  }
  put(H + "6/fan1_input", "0"); // nothing on this header
  put(H + "6/fan2_input", "1140");
  put(H + "6/fan4_input", "655");
  put(H + "6/fan5_input", "1350000"); // noise on an open header
  put(H + "6/fan6_input", "12");
  put("class/dmi/id/board_name", "ROG STRIX X670E-E GAMING WIFI");

  CSensors sensors(sys.string());
  const std::string board = "ROG STRIX X670E-E GAMING WIFI: 33 C", ram = "RAM: 36 C, 36 C",
                    samsung = "Samsung SSD 990 PRO 2TB: 42 C", wd = "WD_BLACK SN850X 2000GB: 39 C";
  Check("2 a desktop: what names itself, and no input that goes nowhere", sensors.Read(),
        {board, ram, "Fan speed: GPU 0 rpm, 1140 rpm, 655 rpm", samsung, wd});

  // a fan that turned and stands still is said; one that never turned is not
  put(H + "6/fan2_input", "0");
  Check("3 a fan that turned and stands still", sensors.Read(),
        {board, ram, "Fan speed: GPU 0 rpm, 0 rpm, 655 rpm", samsung, wd});
  Check("4 the same, for a Kodi that never saw it turn", CSensors(sys.string()).Read(),
        {board, ram, "Fan speed: GPU 0 rpm, 655 rpm", samsung, wd});

  // faults and numbers that are no reading
  put(H + "6/fan4_fault", "1");
  put(H + "6/temp1_input", "-62000");
  put(H + "3/temp1_fault", "1");
  put(H + "4/temp1_input", "0");
  put(H + "2/temp1_input", "not a number");
  put(H + "10/temp1_input", "255850");
  put(H + "5/fan1_enable", "0");
  Check("5 faults, sentinels, no number: nothing of them", CSensors(sys.string()).Read(), {});

  // an input that cannot be read (a file that is not there is one; a folder in its place another)
  fs::remove(sys / (H + "10/temp1_input"));
  fs::create_directories(sys / (H + "10/temp1_input"));
  Check("6 an input that cannot be read", CSensors(sys.string()).Read(), {});

  // the fans that name themselves, more than fit in a line; a board without a name of its own
  fs::remove_all(sys / "class/hwmon");
  put("class/dmi/id/board_name", "To be filled by O.E.M.");
  put(H + "0/name", "asusec");
  put(H + "0/temp2_label", "Motherboard");
  put(H + "0/temp2_input", "34000");
  for (int fan = 1; fan <= 6; ++fan)
  {
    put(H + "0/fan" + std::to_string(fan) + "_input", std::to_string(1000 + fan));
    put(H + "0/fan" + std::to_string(fan) + "_label", "Water Pump " + std::to_string(fan));
  }
  Check("7 fans with names, in as many lines as they need; the sensor's name where the board has none",
        CSensors(sys.string()).Read(),
        {"Motherboard: 34 C",
         "Fan speed: Water Pump 1 1001 rpm, Water Pump 2 1002 rpm, Water Pump 3 1003 rpm",
         "Fan speed: Water Pump 4 1004 rpm, Water Pump 5 1005 rpm, Water Pump 6 1006 rpm"});

  // the drivers that nothing else loads: asked for where the PC has what they read, once, and before
  // the devices are read. The disk of a USB bridge, a CD drive and the other chips of the bus ask
  // for none
  const auto asked = [&sys, &H](const std::string& what, const std::string& want, const std::string& second,
                                const std::vector<std::string>& lines)
  {
    std::string got, later;
    std::string* names = &got;
    CSensors reader(sys.string(),
                    [&](const std::string& driver)
                    {
                      *names += driver + " ";
                      if (driver != "drivetemp")
                        return;
                      fs::create_directories(sys / (H + "20/device"));
                      std::ofstream(sys / (H + "20/name")) << "drivetemp\n";
                      std::ofstream(sys / (H + "20/temp1_input")) << "31000\n";
                      std::ofstream(sys / (H + "20/device/model")) << "WDC WD40EFRX-68N\n";
                    });
    Check(what, reader.Read(), lines);
    names = &later;
    reader.Read();
    ++g_checks;
    const bool ok = got == want && later == second;
    std::cout << (ok ? "ok   " : "FAIL ") << what << ": asked for [" << got << "] then [" << later << "]\n";
    g_failed += !ok;
  };
  fs::remove_all(sys / "class/hwmon");
  put("class/scsi_disk/6:0:0:0/device/vendor", "HIKSEMI ");
  put("class/scsi_device/1:0:0:0/device/vendor", "ATA     ");
  put("bus/i2c/devices/i2c-0/name", "SMBus PIIX4 adapter port 0 at 0b00");
  put("bus/i2c/devices/0-0050/name", "ee1004");
  asked("8 no SATA drive and no DDR5: no driver", "", "", {});
  put("class/scsi_disk/0:0:0:0/device/vendor", "ATA     ");
  put("bus/i2c/devices/0-0051/name", "spd5118");
  put("bus/i2c/devices/0-0053/name", "spd5118");
  asked("9 both: each driver once, and its drive in the same reading", "drivetemp spd5118 ", "",
        {"WDC WD40EFRX-68N: 31 C"});
  Check("10 without a loader, what is there", CSensors(sys.string()).Read(), {"WDC WD40EFRX-68N: 31 C"});

  // nothing is written: the times of the files stay
  std::vector<std::pair<fs::path, fs::file_time_type>> before;
  for (const auto& entry : fs::recursive_directory_iterator(sys))
    before.emplace_back(entry.path(), entry.last_write_time());
  CSensors(sys.string()).Read();
  size_t after = 0;
  bool same = true;
  for (const auto& entry : fs::recursive_directory_iterator(sys))
  {
    same = same && after < before.size() && before[after].first == entry.path() &&
           before[after].second == entry.last_write_time();
    ++after;
  }
  ++g_checks;
  std::cout << (same && after == before.size() ? "ok   " : "FAIL ") << "11 it writes nothing\n";
  g_failed += !(same && after == before.size());

  fs::remove_all(sys);
  std::cout << g_checks << " checks, " << g_failed << " failed\n";
  if (g_failed)
    return 1;
  std::cout << "ALL PASSED\n";
  return 0;
}
