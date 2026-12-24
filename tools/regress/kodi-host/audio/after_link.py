#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Release cached pages after linking a queued audio test. Keep all evidence."""
import os
from pathlib import Path
import stat
import sys


def release(directory, queued):
    if not directory.is_absolute() or directory.resolve(strict=True) != directory:
        raise ValueError("expected a private build directory")
    objects = directory / "o"
    if objects.is_symlink():
        raise ValueError("unexpected object directory")
    files = list(objects.glob("*.o"))
    if not files:
        raise ValueError("no objects after linking")
    # The next positive test may run immediately. The negative controls
    # can wait several minutes in the queue before their first execution.
    if queued:
        files.append(directory / "t")
    for path in files:
        fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
        try:
            info = os.fstat(fd)
            if not stat.S_ISREG(info.st_mode) or info.st_uid != os.geteuid() or not info.st_size:
                raise ValueError(f"invalid build output: {path.name}")
            os.posix_fadvise(fd, 0, 0, os.POSIX_FADV_DONTNEED)
        finally:
            os.close(fd)


if __name__ == "__main__":
    directory = Path(sys.argv[1])
    release(directory, directory.name.startswith("run-"))
