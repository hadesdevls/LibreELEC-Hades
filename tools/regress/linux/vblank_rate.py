#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The refresh rate that a display output really has, from the time and the count of its vertical blanks.

vblank_rate.py [<seconds> [<card> [<crtc>]]]       600 seconds, /dev/dri/card0 and the first CRTC when not said

To run on a PC, while a mode is on the screen: it only reads. The clock of the PC and that of the graphics card are
some parts per million apart, so one mode says little of itself; two do. In 1080p at 24.000 Hz the pixel clock is
whole kHz, exact by nature, and at 23.976 Hz it is not: the difference of the ppm of both is the error of the second.
"""

import ctypes
import fcntl
import os
import sys
import time

DRM_IOCTL_WAIT_VBLANK = 0xC018643A      # _IOWR('d', 0x3a, union drm_wait_vblank)
RELATIVE = 0x1
HIGH_CRTC_SHIFT = 1
RATES = [r / d for r in (24, 25, 30, 48, 50, 60, 100, 120, 144, 240) for d in (1, 1.001)]


class Vblank(ctypes.Structure):
    # the reply: type, sequence, seconds and microseconds of the vertical blank (the request has less)
    _fields_ = [("type", ctypes.c_uint32), ("sequence", ctypes.c_uint32), ("sec", ctypes.c_int64),
                ("usec", ctypes.c_int64)]


def vblank(fd, crtc):
    """The next vertical blank: its count and its time in seconds of CLOCK_MONOTONIC_RAW, which nothing corrects."""
    v = Vblank(RELATIVE | (crtc << HIGH_CRTC_SHIFT), 1, 0, 0)
    fcntl.ioctl(fd, DRM_IOCTL_WAIT_VBLANK, v)
    raw = time.clock_gettime_ns(time.CLOCK_MONOTONIC_RAW) - time.clock_gettime_ns(time.CLOCK_MONOTONIC)
    return v.sequence, v.sec + v.usec / 1e6 + raw / 1e9


def main():
    seconds, card, crtc = ([int(x) for x in sys.argv[1:4]] + [600, 0, 0][len(sys.argv) - 1:])[:3]
    fd = os.open(f"/dev/dri/card{card}", os.O_RDWR | os.O_CLOEXEC)
    first, start = vblank(fd, crtc)
    time.sleep(seconds)
    last, end = vblank(fd, crtc)
    rate = ((last - first) & 0xFFFFFFFF) / (end - start)
    near = min(RATES, key=lambda r: abs(r - rate))
    print(f"{rate:.7f} Hz in {end - start:.0f} s: {near:.3f} Hz {(rate / near - 1) * 1e6:+.2f} ppm")


if __name__ == "__main__":
    main()
