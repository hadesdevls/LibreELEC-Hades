// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
//
// The controllers that appear late, in the joystick add-on of the recipe (joystick_test.sh): its manager, its udev driver and its
// joysticks as they are, over a kernel and a udev of the test. A wireless Xbox 360 pad that is turned on with the receiver already
// connected, and a pad that goes and comes back between two scans.

#include "api/JoystickManager.h"
#include "api/Joystick.h"
#include "log/Log.h"
#include "settings/Settings.h"

#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <libudev.h>
#include <linux/input.h>
#include <map>
#include <memory>
#include <string>
#include <sys/eventfd.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>
#include <vector>

// ---- the kernel: input devices with a name, a number and a place in /sys
namespace
{
struct Device
{
  std::string name, sys, node;
  unsigned int minor = 0;
  bool gone = false;
  std::deque<input_event> events;
};
std::vector<std::shared_ptr<Device>> connected;
std::map<int, std::shared_ptr<Device>> opened;
unsigned int nextInput = 1;

// A new device takes the first minor that is free, and a number in /sys that was never used
std::shared_ptr<Device> Connect(const std::string& name)
{
  auto d = std::make_shared<Device>();
  d->name = name;
  for (d->minor = 64;; d->minor++)
  {
    bool used = false;
    for (const auto& c : connected)
      used = used || c->minor == d->minor;
    if (!used)
      break;
  }
  const std::string event = "event" + std::to_string(d->minor - 64);
  d->sys = "/sys/devices/usb1/input/input" + std::to_string(nextInput++) + "/" + event;
  d->node = "/dev/input/" + event;
  connected.push_back(d);
  return d;
}
void Disconnect(const std::shared_ptr<Device>& d)
{
  d->gone = true;
  std::erase(connected, d);
}
void Press(const std::shared_ptr<Device>& d, int key)
{
  input_event e = {};
  e.type = EV_KEY;
  e.code = static_cast<unsigned short>(key);
  e.value = 1;
  d->events.push_back(e);
}
void Set(void* bits, int n)
{
  auto* b = static_cast<unsigned long*>(bits);
  b[n / (8 * sizeof(long))] |= 1UL << (n % (8 * sizeof(long)));
}
} // namespace

extern "C"
{
int __real_open64(const char* path, int flags, ...);
int __wrap_open64(const char* path, int flags, ...)
{
  for (const auto& d : connected)
    if (d->node == path)
    {
      const int fd = eventfd(0, EFD_CLOEXEC);
      opened[fd] = d;
      return fd;
    }
  return __real_open64(path, flags);
}
int __real_close(int fd);
int __wrap_close(int fd)
{
  opened.erase(fd);
  return __real_close(fd);
}
ssize_t __real_read(int fd, void* to, size_t size);
ssize_t __wrap_read(int fd, void* to, size_t size)
{
  const auto it = opened.find(fd);
  if (it == opened.end())
    return __real_read(fd, to, size);
  if (it->second->gone || it->second->events.empty())
  {
    errno = it->second->gone ? ENODEV : EAGAIN;
    return -1;
  }
  memcpy(to, &it->second->events.front(), sizeof(input_event));
  it->second->events.pop_front();
  return sizeof(input_event);
}
int __real_fstat64(int fd, struct stat64* st);
int __wrap_fstat64(int fd, struct stat64* st)
{
  const auto it = opened.find(fd);
  if (it == opened.end())
    return __real_fstat64(fd, st);
  *st = {};
  st->st_rdev = makedev(13, it->second->minor);
  return 0;
}
int __wrap_ioctl(int fd, unsigned long what, ...)
{
  va_list args;
  va_start(args, what);
  void* to = va_arg(args, void*);
  va_end(args);
  const auto it = opened.find(fd);
  if (it == opened.end() || it->second->gone)
  {
    errno = ENODEV;
    return -1;
  }
  const auto bits = [what](int type) { return (what & ~(static_cast<unsigned long>(_IOC_SIZEMASK) << _IOC_SIZESHIFT)) == EVIOCGBIT(type, 0); };
  if (bits(0))
    Set(to, EV_KEY);
  else if (bits(EV_KEY))
    for (const int key : {BTN_SOUTH, BTN_EAST, BTN_DPAD_UP, BTN_DPAD_DOWN})
      Set(to, key);
  else if (_IOC_NR(what) == _IOC_NR(EVIOCGNAME(0)))
    snprintf(static_cast<char*>(to), _IOC_SIZE(what), "%s", it->second->name.c_str());
  else if (what == EVIOCGID)
    *static_cast<input_id*>(to) = {BUS_USB, 0x045e, 0x02a1, 0x100};
  else if (!bits(EV_ABS) && !bits(EV_FF))
  {
    errno = EINVAL;
    return -1;
  }
  return 0;
}

// ---- udev: those devices, all of them controllers
struct udev
{
};
struct udev_monitor
{
  int fd;
};
struct udev_device
{
  std::shared_ptr<Device> device;
};
struct udev_list_entry
{
  std::string name;
  udev_list_entry* next;
};
struct udev_enumerate
{
  std::deque<udev_list_entry> list;
};
udev* udev_new() { return new udev; }
udev* udev_unref(udev* u) { delete u; return nullptr; }
udev_monitor* udev_monitor_new_from_netlink(udev*, const char*) { return new udev_monitor{eventfd(0, EFD_CLOEXEC)}; }
int udev_monitor_filter_add_match_subsystem_devtype(udev_monitor*, const char*, const char*) { return 0; }
int udev_monitor_enable_receiving(udev_monitor*) { return 0; }
int udev_monitor_get_fd(udev_monitor* m) { return m->fd; }
udev_device* udev_monitor_receive_device(udev_monitor*) { return nullptr; }
udev_monitor* udev_monitor_unref(udev_monitor* m) { __real_close(m->fd); delete m; return nullptr; }
udev_enumerate* udev_enumerate_new(udev*) { return new udev_enumerate; }
int udev_enumerate_add_match_subsystem(udev_enumerate*, const char*) { return 0; }
int udev_enumerate_add_match_property(udev_enumerate*, const char*, const char*) { return 0; }
int udev_enumerate_scan_devices(udev_enumerate* e)
{
  for (const auto& d : connected)
    e->list.push_front({d->sys, e->list.empty() ? nullptr : &e->list.front()});
  return 0;
}
udev_list_entry* udev_enumerate_get_list_entry(udev_enumerate* e) { return e->list.empty() ? nullptr : &e->list.front(); }
udev_enumerate* udev_enumerate_unref(udev_enumerate* e) { delete e; return nullptr; }
udev_list_entry* udev_list_entry_get_next(udev_list_entry* l) { return l->next; }
const char* udev_list_entry_get_name(udev_list_entry* l) { return l->name.c_str(); }
udev_device* udev_device_new_from_syspath(udev*, const char* path)
{
  for (const auto& d : connected)
    if (d->sys == path)
      return new udev_device{d};
  return nullptr;
}
const char* udev_device_get_devnode(udev_device* d) { return d->device->node.c_str(); }
const char* udev_device_get_syspath(udev_device* d) { return d->device->sys.c_str(); }
const char* udev_device_get_action(udev_device*) { return nullptr; }
const char* udev_device_get_property_value(udev_device*, const char*) { return nullptr; }
udev_device* udev_device_unref(udev_device* d) { delete d; return nullptr; }
}

// ---- what Kodi does with the add-on
namespace
{
int bad = 0, checks = 0;
void Check(const char* what, bool ok)
{
  checks++;
  bad += ok ? 0 : 1;
  printf("%s: %s\n", ok ? "ok" : "FAIL", what);
}

JOYSTICK::JoystickVector Scan()
{
  JOYSTICK::JoystickVector found;
  JOYSTICK::CJoystickManager::Get().PerformJoystickScan(found);
  return found;
}

// The buttons that are pressed since the last time: Kodi drops those of a controller that the scan did not give it
std::vector<std::pair<unsigned int, unsigned int>> Pressed(const JOYSTICK::JoystickVector& known)
{
  std::vector<kodi::addon::PeripheralEvent> events;
  JOYSTICK::CJoystickManager::Get().GetEvents(events);
  std::vector<std::pair<unsigned int, unsigned int>> pressed;
  for (const auto& e : events)
    for (const auto& joystick : known)
      if (joystick->Index() == e.PeripheralIndex() && e.Type() == PERIPHERAL_EVENT_TYPE_DRIVER_BUTTON &&
          e.ButtonState() == JOYSTICK_STATE_BUTTON_PRESSED)
        pressed.emplace_back(e.PeripheralIndex(), e.DriverIndex());
  return pressed;
}
} // namespace

int main()
{
  using Buttons = std::vector<std::pair<unsigned int, unsigned int>>;
  auto& manager = JOYSTICK::CJoystickManager::Get();
  manager.Initialize(nullptr);
  manager.SetEnabled(JOYSTICK::EJoystickInterface::UDEV, true);
  Check("nothing connected, nothing found", Scan().empty());

  for (const char* name : {"Xbox 360 Wireless Receiver", "Xbox 360 Wireless Receiver (XBOX)", "Xbox 360 Wireless Receiver (Unofficial)"})
  {
    const auto pad = Connect(name);
    const auto found = Scan();
    Check((std::string(name) + ": found when the pad is turned on, before it is touched").c_str(), found.size() == 1);
    Press(pad, BTN_SOUTH);
    Check((std::string(name) + ": its first press arrives").c_str(), Pressed(found).size() == 1);
    Disconnect(pad);
    Check((std::string(name) + ": gone when it is turned off").c_str(), Scan().empty());
  }

  auto pad = Connect("Wireless Controller");
  auto found = Scan();
  const auto* const first = found.empty() ? nullptr : found.front().get();
  const unsigned int index = found.empty() ? 99 : found.front()->Index();
  found = Scan();
  Check("a pad that stays is the same one in the next scan", found.size() == 1 && found.front().get() == first);
  Press(pad, BTN_SOUTH);
  Check("and it works", Pressed(found) == Buttons{{index, 0}});

  const unsigned int minor = pad->minor;
  Disconnect(pad);
  pad = Connect("Wireless Controller");
  found = Scan();
  Check("a pad that comes back before the next scan has the number of the one that went", pad->minor == minor);
  Press(pad, BTN_EAST);
  Check("it works, in the place that it had", found.size() == 1 && Pressed(found) == Buttons{{index, 1}});

  const auto second = Connect("Wireless Controller");
  found = Scan();
  Press(second, BTN_EAST);
  Press(pad, BTN_SOUTH);
  const auto both = Pressed(found);
  Check("two pads of a kind are two", found.size() == 2 && both.size() == 2 && both[0].first != both[1].first);

  manager.Deinitialize();
  printf("JOYSTICK: %d checks, %d failed\n", checks, bad);
  return bad ? 1 : 0;
}
