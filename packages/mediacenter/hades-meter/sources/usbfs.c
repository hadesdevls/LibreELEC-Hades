/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * The meter through the kernel's own files (/dev/bus/usb): one transfer at a time, waited for. No library of USB: the
 * four kinds of request that a meter needs are four calls.
 */
#include "descriptors.h"
#include "usb.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/usbdevice_fs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

const unsigned long USB_REQUESTS[] = {USBDEVFS_CONTROL, USBDEVFS_BULK, USBDEVFS_CLEAR_HALT, USBDEVFS_RESET};
const int USB_REQUESTS_COUNT = sizeof USB_REQUESTS / sizeof USB_REQUESTS[0];

static int g_fd = -1;
static struct usb_layout g_layout;
static bool g_gone;

/* a number of a file of /sys (-1: it has none) */
static long number_of(int folder, const char* device, const char* name, int base)
{
  char path[320], text[32];
  if (snprintf(path, sizeof path, "%s/%s", device, name) >= (int)sizeof path)
    return -1;
  const int fd = openat(folder, path, O_RDONLY | O_CLOEXEC);
  if (fd < 0)
    return -1;
  const ssize_t size = read(fd, text, sizeof text - 1);
  close(fd);
  if (size <= 0)
    return -1;
  text[size] = 0;
  char* end;
  const long value = strtol(text, &end, base);
  return end == text || (*end && *end != '\n') || value < 0 ? -1 : value;
}

static enum usb_opened take(const char* path, const struct meter_id* id)
{
  const int fd = open(path, O_RDWR | O_CLOEXEC);
  if (fd < 0)
    return errno == ENOENT || errno == ENODEV ? USB_NONE : USB_BUSY;

  unsigned char descriptors[4096];
  size_t size = 0;
  for (ssize_t more; size < sizeof descriptors && (more = read(fd, descriptors + size, sizeof descriptors - size)) > 0;)
    size += (size_t)more;
  if (!descriptors_read(descriptors, size, &g_layout) || g_layout.vendor != id->vendor || g_layout.product != id->product ||
      (!g_layout.out_packet && !id->controlled))
  {
    close(fd);
    return USB_WRONG;
  }

  /* from whatever driver of the kernel has it (a meter that says it is an input device has one), not from another
     program that is measuring with it */
  struct usbdevfs_disconnect_claim claim = {.interface = (unsigned int)g_layout.interface,
                                            .flags = USBDEVFS_DISCONNECT_CLAIM_EXCEPT_DRIVER,
                                            .driver = "usbfs"};
  if (ioctl(fd, USBDEVFS_DISCONNECT_CLAIM, &claim) != 0)
  {
    const bool gone = errno == ENODEV;
    close(fd);
    return gone ? USB_NONE : USB_BUSY;
  }
  /* from here on this file can do nothing to another part of the device */
  unsigned int mine = 1u << g_layout.interface;
  if (ioctl(fd, USBDEVFS_DROP_PRIVILEGES, &mine) != 0)
  {
    close(fd);
    return USB_BUSY;
  }
  g_fd = fd;
  return USB_OPENED;
}

enum usb_opened usb_open(const struct meter_id** id)
{
  enum usb_opened why = USB_NONE;
  DIR* folder = opendir("/sys/bus/usb/devices");
  if (!folder)
    return why;
  for (struct dirent* one; g_fd < 0 && (one = readdir(folder));)
  {
    /* (a device: "2-1.4"; an interface of one, "2-1.4:1.0", and a hub's root, "usb2", are not) */
    if (one->d_name[0] < '0' || one->d_name[0] > '9' || strchr(one->d_name, ':'))
      continue;
    const long vendor = number_of(dirfd(folder), one->d_name, "idVendor", 16);
    const long product = number_of(dirfd(folder), one->d_name, "idProduct", 16);
    for (int i = 0; i < METERS_COUNT && g_fd < 0; ++i)
    {
      if (METERS[i].vendor != vendor || METERS[i].product != product)
        continue;
      const long bus = number_of(dirfd(folder), one->d_name, "busnum", 10);
      const long number = number_of(dirfd(folder), one->d_name, "devnum", 10);
      char path[64];
      if (bus < 0 || number < 0 || bus > 999 || number > 999)
        continue;
      snprintf(path, sizeof path, "/dev/bus/usb/%03ld/%03ld", bus, number);
      const enum usb_opened now = take(path, &METERS[i]);
      if (now != USB_NONE)
      {
        why = now;
        *id = &METERS[i];
      }
    }
  }
  closedir(folder);
  return why;
}

static int result(int value)
{
  if (value >= 0)
    return value;
  const int error = errno;
  if (error == ENODEV || error == ESHUTDOWN)
    __atomic_store_n(&g_gone, true, __ATOMIC_RELAXED);
  return -error;
}

int usb_control(int type, int request, int value, int index, unsigned char* data, int size, int milliseconds)
{
  if (size < 0 || size > 4096)
    return -EINVAL;
  struct usbdevfs_ctrltransfer one = {.bRequestType = (uint8_t)type,
                                      .bRequest = (uint8_t)request,
                                      .wValue = (uint16_t)value,
                                      .wIndex = (uint16_t)index,
                                      .wLength = (uint16_t)size,
                                      .timeout = (uint32_t)milliseconds,
                                      .data = data};
  return result(ioctl(g_fd, USBDEVFS_CONTROL, &one));
}

int usb_transfer(int endpoint, unsigned char* data, int size, int milliseconds)
{
  if (size < 0 || size > 4096 || !usb_packet(endpoint, NULL))
    return -EINVAL;
  struct usbdevfs_bulktransfer one = {.ep = (unsigned int)endpoint,
                                      .len = (unsigned int)size,
                                      .timeout = (unsigned int)milliseconds,
                                      .data = data};
  /* (of an interrupt endpoint too: the kernel sees which it is) */
  return result(ioctl(g_fd, USBDEVFS_BULK, &one));
}

int usb_clear_halt(int endpoint)
{
  unsigned int one = (unsigned int)endpoint;
  return result(ioctl(g_fd, USBDEVFS_CLEAR_HALT, &one));
}

int usb_reset(void)
{
  return result(ioctl(g_fd, USBDEVFS_RESET, NULL));
}

bool usb_gone(void)
{
  return __atomic_load_n(&g_gone, __ATOMIC_RELAXED);
}

int usb_packet(int endpoint, bool* interrupt)
{
  const bool in = endpoint == 0x81;
  if (!in && endpoint != 0x01)
    return 0;
  if (interrupt)
    *interrupt = in ? g_layout.in_interrupt : g_layout.out_interrupt;
  return in ? g_layout.in_packet : g_layout.out_packet;
}
