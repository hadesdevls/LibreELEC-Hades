# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# A mutant of CDVPairingTime: a packet that is given again counts again.
FILE = 'xbmc/cores/VideoPlayer/DVDCodecs/Video/DVPairingTime.h'
PAIRS = [
    ('    m_next.number = (m_count + 1) & NUMBER_MASK;\n',
     '    m_next.number = (++m_count + 1) & NUMBER_MASK;\n'),
]
