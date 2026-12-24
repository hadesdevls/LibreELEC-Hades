/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * The one USB device that this program talks to.
 */
#ifndef HADES_METER_USB_H
#define HADES_METER_USB_H

#include <stdbool.h>
#include <stdint.h>

/* the meters that there are drivers for here, by what USB says of them */
enum meter_driver {
  METER_I1D3,
  METER_SPYD3,
  METER_SPYD4,
  METER_SPYD5,
  METER_SPYDX,
  METER_SPYDX2,
  METER_SPYD2024,
  METER_COLORHUG,
  METER_COLORHUG2
};
struct meter_id
{
  uint16_t vendor, product;
  enum meter_driver driver;
  bool controlled; /* it is asked by control requests alone: it has no endpoint that takes anything */
};
extern const struct meter_id METERS[];
extern const int METERS_COUNT;

enum usb_opened {
  USB_OPENED,
  USB_NONE, /* no meter is plugged in */
  USB_BUSY, /* there is one, and it could not be taken: another program has it */
  USB_WRONG, /* it says that it is a meter, and has not got what that meter has */
};

/* Finds the first meter and takes it for this program; which one it is, when it is busy too. */
enum usb_opened usb_open(const struct meter_id** id);

/* The bytes that went, or an errno less than zero. A read may bring fewer than were asked for. */
int usb_control(int type, int request, int value, int index, unsigned char* data, int size, int milliseconds);
int usb_transfer(int endpoint, unsigned char* data, int size, int milliseconds);
int usb_clear_halt(int endpoint);
int usb_reset(void);

/* Whether it was unplugged. Once it was, it stays so: another program run finds it when it is back. */
bool usb_gone(void);

/* The size of a packet of an endpoint of it (0: it has not got that one), and whether it is an interrupt one */
int usb_packet(int endpoint, bool* interrupt);

/* What the seccomp filter lets by: the ioctls of the functions above, once the device is open */
extern const unsigned long USB_REQUESTS[];
extern const int USB_REQUESTS_COUNT;

#endif
