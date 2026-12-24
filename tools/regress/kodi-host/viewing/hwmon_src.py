# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""In the source, what the host test of HwmonSensors.h does not run: the sensors are read away from the thread that draws
the GUI (Get(false) of CBackgroundReading), only for the page Hardware, nothing there writes, and the only program that
runs is the modprobe that loads a driver, waited for in that same job and with no shell.

Usage: hwmon_src.py <Kodi tree>
"""
import pathlib
import re
import sys

tree = pathlib.Path(sys.argv[1])
window = (tree / "xbmc/windows/GUIWindowSystemInfo.cpp").read_text(encoding="utf-8")
header = (tree / "xbmc/platform/linux/HwmonSensors.h").read_text(encoding="utf-8")
code = re.sub(r"//[^\n]*|/\*.*?\*/", "", header, flags=re.S)
failed = 0


def check(ok, what):
    global failed
    failed += not ok
    print(("ok   " if ok else "FAIL ") + what)


page = re.search(r"else if \(m_section == CONTROL_BT_HARDWARE\)\n  \{\n(.*?)\n  \}\n", window, re.S)
check(bool(page) and page.group(1).count("SetSensorLabels(i)") == 1 and window.count("SetSensorLabels(i)") == 1,
      "the lines are set for the page Hardware, and for no other")
check(window.count("m_sensors.Get(") == 1 and "m_sensors.Get(false)" in window,
      "the thread that draws never waits for a sensor")
check("ofstream" not in code and "fopen" not in code and "system(" not in code and "popen" not in code and
      "spawn" not in code, "nothing is written, and the header runs no program by itself")
loader = re.search(r"\nvoid LoadDriver\(const std::string& driver\)\n\{\n(.*?)\n\}\n", window, re.S)
check(bool(loader) and '{"modprobe", "-q", "--", driver.c_str(), nullptr}' in loader.group(1) and
      "waitpid(pid, &status, 0)" in loader.group(1) and window.count("spawn") == 2 and "popen" not in window and
      window.count("LoadDriver") == 2 and re.search(r'CSensors>\(\s*"/sys", LoadDriver\)', window) is not None,
      "the drivers are loaded with modprobe, without a shell and waited for, by the reading alone")
print("HWMON-SRC PASSED" if not failed else f"HWMON-SRC FAILED: {failed}")
sys.exit(1 if failed else 0)
