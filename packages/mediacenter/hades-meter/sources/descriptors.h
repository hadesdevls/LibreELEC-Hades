/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * What a USB device says of itself, read as what it is: bytes that anybody may have written.
 */
#ifndef HADES_METER_DESCRIPTORS_H
#define HADES_METER_DESCRIPTORS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct usb_layout
{
  uint16_t vendor, product;
  int interface; /* the one that has the endpoints below */
  int in_packet, out_packet; /* the size of their packets (0: there is none out) */
  bool in_interrupt, out_interrupt; /* interrupt; bulk otherwise */
};

/*
 * Reads the device descriptor and the first configuration, as the kernel gives them (/dev/bus/usb): whether there is an
 * interface with a bulk or interrupt endpoint 1 in each direction, which is how most of the meters here talk, or else one
 * that only answers through it (a Spyder 3, 4 or 5, which are asked by control requests). Its other interfaces and
 * settings are passed over.
 */
bool descriptors_read(const unsigned char* data, size_t size, struct usb_layout* out);

#endif
