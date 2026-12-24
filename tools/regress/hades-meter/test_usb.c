/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * In place of usbfs.c in the tests: each transfer goes to a fake meter (fake_meters.py) at the other end of a socket,
 * the one whose number is in HADES_METER_TEST_USB.
 *   asked:    what (one letter: d, its descriptors; k, to take it; c, a control request; t, a transfer; h, to clear a
 *             halt; r, to reset it), type or endpoint, request, 0, value (2), index (2), size (4), milliseconds (4), and the
 *             bytes of a write
 *   answered: the result (4, signed) and, of a read, as many bytes
 */
#include "descriptors.h"
#include "usb.h"

#include <errno.h>
#include <linux/usbdevice_fs.h>
#include <pthread.h>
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
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static void whole(bool out, void* data, size_t size)
{
  for (size_t at = 0; at < size;)
  {
    const ssize_t more = out ? write(g_fd, (char*)data + at, size - at) : read(g_fd, (char*)data + at, size - at);
    if (more <= 0)
      _exit(0); /* the test is over */
    at += (size_t)more;
  }
}

static int ask(char what, int type, int request, int value, int index, unsigned char* data, int size, int milliseconds, bool in)
{
  struct
  {
    uint8_t what, type, request, none;
    uint16_t value, index;
    uint32_t size, milliseconds;
  } head = {(uint8_t)what, (uint8_t)type, (uint8_t)request, 0, (uint16_t)value, (uint16_t)index, (uint32_t)size, (uint32_t)milliseconds};
  int32_t result;
  pthread_mutex_lock(&g_lock);
  whole(true, &head, sizeof head);
  if (!in && size > 0)
    whole(true, data, (size_t)size);
  whole(false, &result, sizeof result);
  if (in && result > size)
    abort(); /* the kernel never gives more than there is room for: a fault of the test */
  if (in && result > 0)
    whole(false, data, (size_t)result);
  pthread_mutex_unlock(&g_lock);
  if (result == -ENODEV)
    __atomic_store_n(&g_gone, true, __ATOMIC_RELAXED);
  return result;
}

enum usb_opened usb_open(const struct meter_id** id)
{
  const char* number = getenv("HADES_METER_TEST_USB");
  unsigned char descriptors[4096];
  g_fd = number ? atoi(number) : -1;
  if (g_fd < 0)
    return USB_NONE;
  const int size = ask('d', 0, 0, 0, 0, descriptors, sizeof descriptors, 0, true);
  if (size <= 0)
    return USB_NONE;
  if (!descriptors_read(descriptors, (size_t)size, &g_layout))
    return USB_WRONG;
  for (int i = 0; i < METERS_COUNT; ++i)
    if (METERS[i].vendor == g_layout.vendor && METERS[i].product == g_layout.product)
    {
      if (!g_layout.out_packet && !METERS[i].controlled)
        return USB_WRONG;
      *id = &METERS[i];
      return ask('k', 0, 0, 0, 0, NULL, 0, 0, false) == -EBUSY ? USB_BUSY : USB_OPENED;
    }
  return USB_NONE;
}

int usb_control(int type, int request, int value, int index, unsigned char* data, int size, int milliseconds)
{
  return ask('c', type, request, value, index, data, size, milliseconds, (type & 0x80) != 0);
}

int usb_transfer(int endpoint, unsigned char* data, int size, int milliseconds)
{
  return ask('t', endpoint, 0, 0, 0, data, size, milliseconds, (endpoint & 0x80) != 0);
}

int usb_clear_halt(int endpoint)
{
  return ask('h', endpoint, 0, 0, 0, NULL, 0, 0, false);
}

int usb_reset(void)
{
  return ask('r', 0, 0, 0, 0, NULL, 0, 0, false);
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
