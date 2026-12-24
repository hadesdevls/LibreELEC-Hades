/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 */
#include "descriptors.h"

#include <string.h>

static uint16_t word(const unsigned char* at)
{
  return (uint16_t)(at[0] | at[1] << 8);
}

static bool both(const struct usb_layout* one)
{
  return one->in_packet && one->out_packet;
}

bool descriptors_read(const unsigned char* data, size_t size, struct usb_layout* out)
{
  enum { DEVICE = 1, CONFIGURATION = 2, INTERFACE = 4, ENDPOINT = 5 };

  memset(out, 0, sizeof *out);
  out->interface = -1;
  if (size < 18 + 9 || data[0] != 18 || data[1] != DEVICE)
    return false;
  out->vendor = word(data + 8);
  out->product = word(data + 10);

  data += 18;
  size -= 18;
  if (data[0] != 9 || data[1] != CONFIGURATION)
    return false;
  const size_t total = word(data + 2);
  if (total < size)
    size = total;

  struct usb_layout answers = {.interface = -1}; /* the first one that only answers */
  int interface = -1;
  for (size_t at = data[0]; at + 2 <= size && data[at] >= 2 && at + data[at] <= size; at += data[at])
  {
    const unsigned char* one = data + at;
    if (one[1] == CONFIGURATION)
      break;
    if (one[1] == INTERFACE)
    {
      if (both(out))
        break;
      if (out->in_packet && !answers.in_packet)
        answers = *out;
      /* (another setting of an interface would have to be asked for: no meter here has one) */
      interface = one[0] >= 9 && one[3] == 0 && one[2] < 32 ? one[2] : -1;
      out->in_packet = out->out_packet = 0;
    }
    else if (one[1] == ENDPOINT && one[0] >= 7 && interface >= 0)
    {
      const int type = one[3] & 3, packet = word(one + 4) & 0x7ff;
      if ((type != 2 && type != 3) || packet < 8 || packet > 1024)
        continue;
      if (one[2] == 0x81)
        out->in_packet = packet, out->in_interrupt = type == 3;
      else if (one[2] == 0x01)
        out->out_packet = packet, out->out_interrupt = type == 3;
      else
        continue;
      out->interface = interface;
    }
  }
  if (!both(out) && answers.in_packet)
    *out = answers;
  return out->in_packet != 0;
}
