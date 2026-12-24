# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# A mutant of CDVPairingTime: no new run starts where the times go back.
FILE = 'xbmc/cores/VideoPlayer/DVDCodecs/Video/DVPairingTime.h'
PAIRS = [
    ('m_lastDts - dts >= BACK && m_latest != AV_NOPTS_VALUE)',
     'm_lastDts - dts >= INT64_MAX / 2 && m_latest != AV_NOPTS_VALUE)'),
]
