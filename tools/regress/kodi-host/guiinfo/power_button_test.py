#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
"""The power button of a laptop, which its firmware gives on a device with other keys (HADES_POWER_BUTTON, from
70-libinput-ignore-power-button.rules): Kodi does not take that device for itself, so that logind sees the button, and
does nothing of its own with it. The other keys of that device, and the power key of a keyboard, go on as they were.
The opening of a device and what is done with a key are those of LibInputHandler.cpp, over a udev and a libinput of the
test. And the other way: each part undone must fail."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

source = (Path(sys.argv[1]) / "xbmc/platform/linux/input/LibInputHandler.cpp").read_text()
opening = source[source.index("namespace\n{\n// Hades: a device of the computer"):source.index("static void close_restricted(")]
case = source[source.index("    case LIBINPUT_EVENT_KEYBOARD_KEY:"):source.index("    case LIBINPUT_EVENT_TOUCH_DOWN:")]
given = re.search(r"libinput_udev_create_context\(&m_interface, (\w+), m_udev\)", source).group(1)
program = r'''
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cerrno>
#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <vector>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

enum { LOGERROR, LOGWARNING, LOGDEBUG, LOGINFO };
struct CLog { template<class... A> static void Log(A&&...) {} };

// a udev whose devices are known by the number of /dev/null and the like
struct udev {};
struct udev_device { const char* power; int users; };
std::map<dev_t, udev_device> known;
udev_device* udev_device_new_from_devnum(udev* context, char type, dev_t number)
{
  if (!context || type != 'c' || !known.count(number)) return nullptr;
  ++known[number].users;
  return &known[number];
}
const char* udev_device_get_property_value(udev_device* device, const char* name)
{
  return std::string(name) == "HADES_POWER_BUTTON" ? device->power : nullptr;
}
void udev_device_unref(udev_device* device) { --device->users; }

std::vector<int> grabbed;
int test_ioctl(int fd, unsigned long request, void* value)
{
  if (request == EVIOCGRAB && value) grabbed.push_back(fd);
  return 0;
}
#define ioctl test_ioctl
@OPENING@
#undef ioctl

struct libinput_device { udev_device* device; };
struct libinput_event { libinput_device* device; uint32_t key; };
using libinput_event_keyboard = libinput_event;
enum { LIBINPUT_EVENT_KEYBOARD_KEY = 1 };
libinput_event_keyboard* libinput_event_get_keyboard_event(libinput_event* ev) { return ev; }
uint32_t libinput_event_keyboard_get_key(libinput_event_keyboard* ev) { return ev->key; }
udev_device* libinput_device_get_udev_device(libinput_device* dev)
{
  if (dev->device) ++dev->device->users;
  return dev->device;
}
struct Keyboard
{
  std::vector<uint32_t> keys;
  void ProcessKey(libinput_event_keyboard* ev) { keys.push_back(ev->key); }
  void UpdateLeds(libinput_device*) {}
} keyboard, *m_keyboard = &keyboard;
void ProcessEvent(libinput_event* ev)
{
  libinput_device* dev = ev->device;
  switch (LIBINPUT_EVENT_KEYBOARD_KEY)
  {
@CASE@
  }
}

int failed = 0;
void check(bool ok, const char* what) { if (!ok) { ++failed; std::printf("FAIL %s\n", what); } }

int main()
{
  struct Kind { const char* path; const char* power; bool ours; const char* name; };
  const Kind kinds[] = {{"/dev/null", "1", true, "a laptop"}, {"/dev/zero", nullptr, false, "a keyboard"},
                        {"/dev/full", "0", false, "a device that says no"}};
  udev context;
  udev *m_udev = &context, *const none = nullptr;
  (void)m_udev; (void)none;
  for (const Kind& kind : kinds)
  {
    struct stat info;
    check(stat(kind.path, &info) == 0, "the devices of the test");
    udev_device& device = known[info.st_rdev] = {kind.power, 0};
    grabbed.clear();
    const int fd = open_restricted(kind.path, O_RDONLY | O_CLOEXEC, @GIVEN@);
    check(fd >= 0, "it opens");
    check(grabbed.empty() == kind.ours, kind.ours ? "the system sees the button of a laptop" : "Kodi takes any other device");
    keyboard.keys.clear();
    libinput_device input{&device};
    for (uint32_t key : {KEY_VOLUMEUP, KEY_POWER, KEY_SLEEP, KEY_BRIGHTNESSUP, KEY_LEFT})
    {
      libinput_event ev{&input, key};
      ProcessEvent(&ev);
    }
    const std::vector<uint32_t> all{KEY_VOLUMEUP, KEY_POWER, KEY_SLEEP, KEY_BRIGHTNESSUP, KEY_LEFT};
    const std::vector<uint32_t> rest{KEY_VOLUMEUP, KEY_BRIGHTNESSUP, KEY_LEFT};
    check(keyboard.keys == (kind.ours ? rest : all), kind.ours ? "the keys of a laptop but that one" : "every key of any other device");
    check(device.users == 0, "udev is given back what it lent");
    close(fd);
  }
  // one that udev does not know is any other device
  grabbed.clear();
  const int fd = open_restricted("/dev/urandom", O_RDONLY | O_CLOEXEC, @GIVEN@);
  check(fd >= 0 && grabbed.size() == 1, "one that udev does not know");
  close(fd);
  check(open_restricted("/dev/there-is-none", O_RDONLY, @GIVEN@) == -ENOENT, "one that does not open");
  return failed;
}
'''


def run(work, opening, case, given):
    src, exe = Path(work) / "power.cpp", Path(work) / "power"
    given = "m_udev" if given == "m_udev" else "none"
    src.write_text(program.replace("@OPENING@", opening).replace("@CASE@", case).replace("@GIVEN@", given))
    subprocess.run(["g++", "-std=c++20", "-Wall", "-Werror", "-Wno-unused", "-O1",
                    "-fsanitize=address,undefined", src, "-o", exe], check=True)
    out = subprocess.run([exe], timeout=15, capture_output=True, text=True)
    return [line for line in (out.stdout + out.stderr).splitlines() if line] + ([] if out.returncode == 0 or out.stdout else ["FAIL it ended"])


def without(text, part, other):
    assert text.count(part) == 1, part
    return text.replace(part, other)


with tempfile.TemporaryDirectory() as work:
    said = run(work, opening, case, given)
    if said:
        sys.exit("\n".join(said))
    wrong = {
        "taken all the same": (without(opening, "if (HasPowerButton(static_cast<udev*>(user_data), fd))\n    return fd;", ""), case, given),
        "no udev to ask": (opening, case, "nullptr"),
        "only whether it is there": (without(opening, 'value && std::string_view(value) == "1"', "value"), case, given),
        "the menu of Kodi too": (opening, without(case, "(key == KEY_POWER || key == KEY_SLEEP)", "key == KEY_RESERVED"), given),
        "sleep forgotten": (opening, without(case, "(key == KEY_POWER || key == KEY_SLEEP)", "key == KEY_POWER"), given),
        "of any keyboard": (opening, re.sub(r"\s*&&\s*HasPowerButton\(libinput_device_get_udev_device\(dev\)\)", "", case), given),
        "no key of it": (opening, without(case, "(key == KEY_POWER || key == KEY_SLEEP) &&", ""), given),
    }
    missed = [name for name, parts in wrong.items() if not run(work, *parts)]
    if missed:
        sys.exit("FAIL not noticed: " + ", ".join(missed))
print(f"PASS power button of a laptop: 3 kinds of device, 5 keys, {len(wrong)} errors noticed")
