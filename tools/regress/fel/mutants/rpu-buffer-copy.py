# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Copy even when FFmpeg has given us a complete buffer to retain.
FILE = 'xbmc/cores/VideoPlayer/DVDCodecs/Video/DVMetadataBuffer.h'
PAIRS = [('if (owner->buffer && size == owner->size)', 'if (false)')]
