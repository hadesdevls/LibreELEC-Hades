#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
'''marks.py put <folder>: three small files with a mark in that folder, out to the drive.
marks.py count <disk>...: how many times that mark is on each of those disks (sdb: /dev/sdb), read whole from the disk.
(The mark is put together here, so that this file does not have it.)'''
import os
import sys

MARK = b'-'.join((b'HADES', b'WAS', b'HERE', b'7Q41'))
if sys.argv[1] == 'put':
    for n in range(3):
        with open(f'{sys.argv[2]}/mark{n}', 'wb') as f:
            f.write(MARK * 8 + b'\n')
            f.flush()
            os.fsync(f.fileno())
else:
    for name in sys.argv[2:]:
        fd, found, tail = os.open('/dev/' + name, os.O_RDONLY), 0, b''
        os.posix_fadvise(fd, 0, 0, os.POSIX_FADV_DONTNEED)
        while piece := os.read(fd, 4 << 20):
            piece = tail + piece
            found += piece.count(MARK)
            tail = piece[1 - len(MARK):]
        os.close(fd)
        print(name, found // 8, 'marks')
